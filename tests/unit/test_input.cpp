#include <catch2/catch_test_macros.hpp>
#include <random>
#include <vector>

#include "input.h"

using namespace dorli;

namespace {

std::vector<std::string> names(InputDecoder& d) {
    std::vector<std::string> out;
    while (const auto e = d.next()) {
        out.push_back(e->type == Event::Type::paste ? "Paste:" + e->text
                      : e->type == Event::Type::mouse ? "Mouse:" + std::to_string(e->mouse.button) + ":" +
                                                            std::to_string(e->mouse.x) + ":" + std::to_string(e->mouse.y)
                      : e->text);
    }
    return out;
}

std::vector<std::string> all_at_once(const std::string& bytes) {
    InputDecoder d;
    d.feed(bytes);
    d.idle(InputDecoder::escape_ms);
    return names(d);
}

std::vector<std::string> byte_by_byte(const std::string& bytes) {
    InputDecoder d;
    for (const char c : bytes) d.feed({&c, 1});
    d.idle(InputDecoder::escape_ms);
    return names(d);
}

using Names = std::vector<std::string>;

void check(const std::string& bytes, const Names& expected) {
    CAPTURE(bytes);
    CHECK(all_at_once(bytes) == expected);
    CHECK(byte_by_byte(bytes) == expected);
}

}  // namespace

TEST_CASE("letters of every alphabet") {
    const std::string alphabet = "абвгдеёжзийклмнопрстуфхцчшщъыьэюяАБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯґєіїәғқңөұүһ";
    Names letters;
    for (std::size_t i = 0; i < alphabet.size(); i += 2) letters.push_back(alphabet.substr(i, 2));
    check(alphabet, letters);
    check("漢🙂é", {"漢", "🙂", "é"});
    check("и\u0306", {"и", "\u0306"});
}

TEST_CASE("half a letter waits for the rest") {
    InputDecoder d;
    d.feed("\xD0");
    CHECK(d.patience() == InputDecoder::lost_ms);
    d.idle(InputDecoder::escape_ms);
    CHECK(names(d).empty());
    d.feed("\xAF");
    CHECK(names(d) == Names{"Я"});
    d.feed("\xD0");
    d.idle(InputDecoder::lost_ms);
    CHECK(names(d) == Names{"\uFFFD"});
    CHECK(d.patience() == -1);
}

TEST_CASE("keys") {
    check("\r\t\x7F\x01\x1A", {"Enter", "Tab", "Backspace", "C-a", "C-z"});
    check(std::string(1, '\0'), {"C-Space"});
    check("\x1b[A\x1bOB\x1b[1;5C\x1b[1;4D", {"Up", "Down", "C-Right", "M-S-Left"});
    check("\x1b[3~\x1b[15~\x1b[18;2~\x1bOP\x1b[Z", {"Del", "F5", "S-F7", "F1", "S-Tab"});
    check("\x1bx\x1bX\x1bч\x1bЧ", {"M-x", "M-S-x", "M-x", "M-S-x"});
    check("\x1b[27;5;13~\x1b[1103u\x1b[1099;5u", {"C-Enter", "я", "C-s"});
    check("\x1b[<0;10;5M\x1b[<65;1;1M", {"Mouse:0:9:4", "Mouse:65:0:0"});
}

TEST_CASE("a single Esc") {
    check("\x1b", {"Esc"});
    check("\x1b\x1b", {"Esc", "Esc"});
    check("\x1b\x1b[A", {"Esc", "Up"});
    InputDecoder d;
    d.feed("\x1b");
    CHECK(d.patience() == InputDecoder::escape_ms);
    CHECK(names(d).empty());
    d.idle(InputDecoder::escape_ms);
    d.feed("ж");
    CHECK(names(d) == Names{"Esc", "ж"});
}

TEST_CASE("unknown sequences type nothing") {
    check("\x1b[?1;2c\x1b[99~\x1b[Iа", {"а"});
    check("\x1b[12\x1b[A", {"Up"});
}

TEST_CASE("a paste is one event") {
    check("\x1b[200~один\r\nдва\rтри\nq\x1b[201~ж", {"Paste:один\nдва\nтри\nq", "ж"});
    check("\x1b[200~\x1b[A\x01\x1b[201~", {"Paste:\x1b[A\x01"});
    check("\x1b[200~\x1b[201~", {"Paste:"});
}

TEST_CASE("a megabyte of Cyrillic is pasted whole") {
    std::string text;
    while (text.size() < 1 << 20) text += "Съешь ещё этих мягких французских булок\n";
    const std::string bytes = "\x1b[200~" + text + "\x1b[201~";
    InputDecoder d;
    for (std::size_t i = 0; i < bytes.size(); i += 4093) d.feed(std::string_view(bytes).substr(i, 4093));
    const auto e = d.next();
    REQUIRE(e);
    CHECK(e->type == Event::Type::paste);
    CHECK(e->text == text);
    CHECK_FALSE(d.next());
}

TEST_CASE("a paste whose end was lost is not lost itself") {
    InputDecoder d;
    d.feed("\x1b[200~важный текст");
    CHECK(d.patience() == InputDecoder::lost_ms);
    CHECK(names(d).empty());
    d.idle(InputDecoder::lost_ms);
    d.feed("\r");
    CHECK(names(d) == Names{"Paste:важный текст", "Enter"});
}

TEST_CASE("the way the bytes are cut changes nothing") {
    const Names pieces = {"я", "a", "🙂", "\x1b[A", "\x1b[1;5C", "\x1bOP", "\x1bж", "\r", "\x7F", "\x1b[200~б\r\nв\x1b[201~",
                          "\xFF", "\xD0", "\x1b[<0;3;4M", "\x1b[", "\x1b", "[", "\xE2\x82"};
    std::mt19937 random(7);
    for (int round = 0; round < 5000; ++round) {
        std::string bytes;
        for (int i = 0; i < 8; ++i) bytes += pieces[random() % pieces.size()];
        CAPTURE(bytes);
        InputDecoder whole, cut;
        whole.feed(bytes);
        for (std::size_t i = 0; i < bytes.size();) {
            const std::size_t n = 1 + random() % 5;
            cut.feed(std::string_view(bytes).substr(i, n));
            i += n;
        }
        for (int i = 0; i < 80; ++i) {
            whole.idle(InputDecoder::lost_ms);
            cut.idle(InputDecoder::lost_ms);
        }
        CHECK(whole.patience() == -1);
        REQUIRE(names(whole) == names(cut));
    }
}
