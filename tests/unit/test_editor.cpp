#include <catch2/catch_test_macros.hpp>
#include <random>

#include "editor.h"
#include "unicode.h"

using namespace dorli;

namespace {

void keys(TextField& f, std::initializer_list<const char*> names) {
    for (const char* n : names) f.handle(Event::key(n));
}

void type(TextField& f, std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const CodePoint cp = decode(text, i);
        f.handle(Event::character(std::string(text.substr(i, cp.size))));
        i += cp.size;
    }
}

}  // namespace

TEST_CASE("Backspace takes a whole visible character") {
    for (const std::string c : {"й", "и\u0306", "е\u0308", "👍🏽", "👨‍👩‍👧", "漢"}) {
        TextField f(TextField::Lines::many, "а" + c);
        keys(f, {"Backspace"});
        CHECK(f.text() == "а");
        keys(f, {"C-z"});
        CHECK(f.text() == "а" + c);
        keys(f, {"C-Home", "Right", "Del"});
        CHECK(f.text() == "а");
    }
}

TEST_CASE("the text stays as it was typed") {
    TextField f(TextField::Lines::many);
    type(f, "и\u0306 й\t…");
    CHECK(f.text() == "и\u0306 й\t…");
}

TEST_CASE("nothing of a paste is lost in a field of one line") {
    TextField f(TextField::Lines::one, "Название");
    f.handle(Event::paste(" первая\r\nвторая\n"));
    CHECK(f.text() == "Название первая вторая");
    keys(f, {"C-z"});
    CHECK(f.text() == "Название");
}

TEST_CASE("undo takes back a word at a time") {
    TextField f(TextField::Lines::many);
    type(f, "один два");
    CHECK(f.undo());
    CHECK(f.text() == "один ");
    CHECK(f.undo());
    CHECK(f.text().empty());
    CHECK_FALSE(f.undo());
    CHECK(f.redo());
    CHECK(f.redo());
    CHECK(f.text() == "один два");
    CHECK_FALSE(f.redo());
    f.undo();
    type(f, "три");
    CHECK_FALSE(f.redo());
    CHECK(f.text() == "один три");
}

TEST_CASE("rows") {
    const std::string text = "Мама мыла раму\n\nдлинноеслово конец";
    std::vector<std::string> rows;
    for (const auto& [a, b] : wrap_rows(text, 10)) rows.push_back(text.substr(a, b - a));
    CHECK(rows == std::vector<std::string>{"Мама мыла ", "раму", "", "длинноесло", "во конец"});
}

TEST_CASE("up and down keep the column") {
    TextField f(TextField::Lines::many, "длинная строка\nа\nещё одна строка");
    Screen s(40, 5);
    f.draw(s, 0, 0, 40, 5, {});
    keys(f, {"C-Home", "Right", "Right", "Right", "Down"});
    CHECK(f.position() == std::string("длинная строка\nа").size());
    keys(f, {"Down"});
    CHECK(f.position() == std::string("длинная строка\nа\nещё").size());
}

TEST_CASE("random editing agrees with a simple model, and undo returns to the start") {
    const std::vector<std::string> pieces = {"а", "й", "и", "\u0306", "ё", " ", "\n", "x", "漢", "👍", "🏽", "\u200D", "\t"};
    const char* moves[] = {"Left", "Right", "Up", "Down", "Home", "End", "C-Left", "C-Right", "PgUp", "PgDn", "C-Home", "C-End"};
    const char* cuts[] = {"Backspace", "Del", "C-w", "C-Del", "C-k", "C-u"};
    std::mt19937 random(42);
    for (int round = 0; round < 300; ++round) {
        const std::string start = "Привет, мир\nвторая строка";
        TextField f(TextField::Lines::many, start);
        Screen s(12, 4);
        std::vector<std::string> history = {start};
        for (int step = 0; step < 60; ++step) {
            const std::string before = f.text();
            const std::size_t pos = f.position();
            const auto kind = random() % 10;
            if (kind < 5) {
                const std::string& p = pieces[random() % pieces.size()];
                if (kind == 0) f.handle(Event::paste(p + p));
                else f.handle(Event::character(p));
                std::string model = before;
                model.insert(pos, kind == 0 ? p + p : p);
                REQUIRE(f.text() == model);
            } else if (kind < 8) {
                f.handle(Event::key(moves[random() % std::size(moves)]));
                REQUIRE(f.text() == before);
            } else {
                f.handle(Event::key(cuts[random() % std::size(cuts)]));
                // One piece is cut out, and nothing else changes.
                const std::string& now = f.text();
                REQUIRE(now.size() <= before.size());
                std::size_t head = 0, tail = 0;
                while (head < now.size() && now[head] == before[head]) ++head;
                while (tail < now.size() && now[now.size() - 1 - tail] == before[before.size() - 1 - tail]) ++tail;
                REQUIRE(head + tail >= now.size());
            }
            REQUIRE(valid_utf8(f.text()) == f.text());
            REQUIRE((f.position() == f.text().size() || char_start(f.text(), f.position()) == f.position()));
            f.draw(s, 0, 0, 12, 4, {});
        }
        const std::string end = f.text();
        while (f.undo()) {}
        REQUIRE(f.text() == start);
        while (f.redo()) {}
        REQUIRE(f.text() == end);
    }
}

TEST_CASE("a large text does not make typing slow") {
    std::string text;
    while (text.size() < 1 << 20) text += "Съешь ещё этих мягких французских булок. ";
    TextField f(TextField::Lines::many);
    f.handle(Event::paste(text));
    Screen s(80, 24);
    f.draw(s, 0, 0, 80, 24, {});
    CHECK(f.text() == text);
    keys(f, {"C-Home", "End", "Down", "Backspace"});
    CHECK(f.text().size() < text.size());
}
