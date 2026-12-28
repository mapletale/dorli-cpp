// A long walk through the whole program: random keys, pastes, clicks and sizes of the window over a library that has
// everything, with sites that answer anything, and now and then a disk that fails.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators_all.hpp>
#include <random>

#include "ai.h"
#include "backup.h"
#include "dictionaries.h"
#include "dlbook.h"
#include "program.h"
#include "sha256.h"
#include "unicode.h"
#include "zipped.h"

namespace {

// Every step fails with this probability, like a disk that is full at times.
struct BadDisk final : Disk {
    std::mt19937* random = nullptr;
    unsigned percent = 0;

    void try_it(const Path& p) {
        if (percent > 0 && (*random)() % 100 < percent) throw DiskError(std::make_error_code(std::errc::no_space_on_device), p);
    }
    void write(const Path& p, std::string_view data, bool durable) override {
        try_it(p);
        Disk::write(p, data, durable);
    }
    void append(const Path& p, std::string_view data, bool durable) override {
        try_it(p);
        Disk::append(p, data, durable);
    }
    void replace(const Path& a, const Path& b) override {
        try_it(b);
        Disk::replace(a, b);
    }
    void remove(const Path& p) override {
        try_it(p);
        Disk::remove(p);
    }
    void make_dirs(const Path& p) override {
        try_it(p);
        Disk::make_dirs(p);
    }
    void link(const Path& a, const Path& b) override {
        try_it(b);
        Disk::link(a, b);
    }
};

std::string long_text() {
    std::string out = "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\"><description><title-info><book-title>Mice: лиса</book-title>"
                      "<lang>en</lang></title-info></description><body>";
    for (int c = 1; c <= 3; ++c) {
        out += "<section><title><p>Глава " + std::to_string(c) + "</p></title><p>Mice went <a l:href=\"#n1\" type=\"note\">[1]</a> home, "
               "<a l:href=\"http://example.org/\">there</a>.</p>";
        for (int i = 0; i < 15; ++i) out += "<p>Лиса бежала домой, " + std::to_string(i) + " 你好 e\u0301 🦊 went running through the forest.</p>";
        out += "</section>";
    }
    return out + "</body><body name=\"notes\"><section id=\"n1\"><title><p>1</p></title><p>Рыжий зверь.</p></section></body></FictionBook>";
}

struct World : Program {
    World() {
        put(books / path_of("длинная.fb2"), long_text());
        put(books / "two.zip", zipped({{"in/one.fb2", fb2("Один")}, {"in/two.fb2", fb2("Два")}}));
        put(books / "plain.txt", "Просто текст\n\nбез названия, but with words.\n");
        put(books / "bad.epub", "PK broken");
        put(t.path / "mine.dsl", "#NAME \"Мой\"\n#INDEX_LANGUAGE \"English\"\n#CONTENTS_LANGUAGE \"Russian\"\n\nmouse\n\t[b]мышь[/b]\nhome\n\tдом\nrun\n\tбежать\n");
        put(t.path / "bad.dsl", "#NAME");
        scan();
        add_dictionary(disk, data / "dictionaries", t.path / "mine.dsl");
        Library library(disk, data);
        back_up(library, t.path / "full.zip", {}, true);
    }
};

std::unique_ptr<FakeNet> any_site(std::mt19937& random) {
    auto net = std::make_unique<FakeNet>();
    const auto any = [&](const std::vector<std::string>& from) { return from[random() % from.size()]; };
    net->answers = {
        {"openlibrary.org/search", any({R"({"docs": [{"key": "/works/OL1W", "title": "Альфа", "author_name": ["Ким"], "first_publish_year": 1961, "subject": ["sea"]}]})",
                                        R"({"docs": 5})", "<html>", R"({"docs": [{"title": null}, 7, {"title": "Бета", "isbn": {"a": 1}}]})", "slow"})},
        {"openlibrary.org/works", any({R"({"description": {"value": "О море."}})", "[]", "slow", R"({"description": 7})"})},
        {"fantlab.ru/search", any({R"([{"work_id": 1, "rusname": "Альфа", "year": 1961}])", "{}", "slow", "null"})},
        {"fantlab.ru/work", any({R"({"work_description": "[b]О море[/b]"})", "5"})},
        {"freedict-database.json", any({R"([{"name": "eng-rus", "headwords": "4", "releases": [{"platform": "stardict", "date": "2",
            "URL": "https://x.org/new.tar.xz", "size": "100", "checksum": "00"}]}])", "[]", "{}", "slow"})},
        {"new.tar.xz", any({"broken", "slow"})}};
    return net;
}

}  // namespace

TEST_CASE("a long walk through the whole program", "[random]") {
    // DORLI_SEEDS=2000 is a long run by hand, DORLI_FIRST its first number.
    static const Path wanted = environment("DORLI_SEEDS"), from = environment("DORLI_FIRST");
    static const unsigned count = wanted.empty() ? 6 : static_cast<unsigned>(std::stoul(wanted.string()));
    static const unsigned first = from.empty() ? 1 : static_cast<unsigned>(std::stoul(from.string()));
    const unsigned seed = GENERATE(range(first, first + count));
    INFO("seed " << seed);
    std::mt19937 random(seed);
    const auto any = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const auto pick = [&](const auto& all) { return all[any(all.size())]; };

    World p;
    std::map<Path, std::string> before;
    for (const auto& f : std::filesystem::directory_iterator(p.books)) before[f.path()] = sha256(read_file(f.path()));
    std::vector<std::string> ids;
    std::string zip_path = utf8_of(p.t.path / "full.zip");
    {
        const Library library(p.disk, p.data);
        for (const auto& row : library.rows()) ids.push_back(row.first);
        REQUIRE(ids.size() == 7);
    }
    const auto answer = [&] {
        Json a = {{"id", any(5) ? ai_ref(pick(ids)) : "lost"}, {"title", pick(std::vector<std::string>{"Альфа", "?", "Mice"})}, {"score", any(12)},
                  {"fame", any(7)}, {"verdict", "Хорошо, \"но\" длинно"}, {"tags", {"море", "ночь"}}, {"series", "Цикл"}, {"number", any(4)},
                  {"strengths", {"да"}}, {"weaknesses", {"нет"}}};
        std::string text = Json::array({a, a}).dump(1);
        if (any(3) == 0) text.resize(any(text.size()));
        while (valid_utf8(text) != text) text.pop_back();
        return text;
    };

    const std::vector<std::string> keys = {
        "Up",    "Down",  "Left",  "Right",  "PgUp",   "PgDn",   "Home",   "End",    "Tab",  "S-Tab", "Ins",   "Del",    "Backspace",
        "F1",    "F2",    "F3",    "F4",     "F5",     "S-F5",   "F6",     "F7",     "S-F7", "F8",    "F9",    "C-a",    "C-t",
        "C-l",   "C-b",   "C-e",   "C-z",    "C-y",    "C-v",    "C-p",    "C-d",    "C-n",  "C-u",   "C-k",   "C-s",    "C-c",
        "C-f",   "C-w",   "M-l",   "M-b",    "M-i",    "M-v",    "M-h",    "C-Home", "C-End", "S-Up", "S-Down", "S-Left", "S-Right",
        "S-End", "S-PgDn", "C-Left", "C-Right", "S-Ins", "M-Left", "F10", "Stop"};
    const std::vector<std::string> letters = {"b", "c", "f", "g", "h", "j", "l", "n", "N", "u", "v", "y", "t", "/", "+", "-", "1", "2", "3", "0", "a", "d", "e", "k", "m",
                                              "o", "p", "q", "r", "s", "w", "x", " ", "ф", "ы", "е", "н", "Ё", "л", "漢", "🙂", "\"", ":", "(", "é", "\u0301", ";"};
    const std::vector<std::string> words = {"mouse", "went", "Альфа", "tag:none OR ", "ai:>=5 ", "море; ночь", "50%", "full.zip", "mine.dsl", ".", "..", "note:", "/", "лиса", "-", "2000..", "e\u0301"};
    const auto type = [&](const std::string& text) {
        for (const char32_t c : from_utf8(text)) p.console.events.push_back(Event::character(to_utf8(Text(1, c))));
    };
    for (int i = 0; i < 1200; ++i) {
        const std::size_t kind = any(100);
        if (kind < 25) {
            p.console.events.push_back(Event::key("Enter"));
        } else if (kind < 35) {
            p.console.events.push_back(Event::key("Esc"));
        } else if (kind < 65) {
            p.console.events.push_back(Event::key(pick(keys)));
        } else if (kind < 80) {
            type(pick(letters));
        } else if (kind < 85) {
            type(pick(words));
        } else if (kind < 88) {         // a command of the menu
            p.console.events.push_back(Event::key(pick(std::vector<std::string>{"M-l", "M-b", "M-i", "M-v"})));
            for (std::size_t n = any(18); n > 0; --n) p.console.events.push_back(Event::key("Down"));
            p.console.events.push_back(Event::key("Enter"));
        } else if (kind < 89) {         // the longer ways: a backup, a restore, a dictionary, the book folder, a pack
            static const std::vector<std::pair<std::string, int>> ways = {{"M-l", 10}, {"M-l", 11}, {"M-l", 7}, {"M-l", 3}, {"M-l", 2}, {"M-l", 8}, {"M-b", 9}, {"M-b", 16}};
            const auto& [menu, down] = pick(ways);
            // From the list: whatever is open is left first.
            for (int n = 0; n < 5; ++n) p.console.events.push_back(Event::key("Esc"));
            p.console.events.push_back(Event::key(menu));
            for (int n = 0; n < down; ++n) p.console.events.push_back(Event::key("Down"));
            p.console.events.push_back(Event::key("Enter"));
            if (any(2)) p.console.events.push_back(Event::key("Down"));
            p.console.events.push_back(Event::key("Enter"));
            const std::string name = pick(std::vector<std::string>{"full.zip", "mine.dsl", "bad.dsl", "new", ""});
            type(any(2) ? name : utf8_of(p.t.path / path_of(name)));
            for (std::size_t n = any(6); n > 0; --n) p.console.events.push_back(Event::key(pick(std::vector<std::string>{"Enter", "Enter", "Right", "Stop"})));
        } else if (kind < 90) {
            p.console.events.push_back(Event::paste(any(2) ? answer() : "вставка\n\tстрока \x07"));
        } else if (kind < 91) {
            p.console.events.push_back(Event::paste(zip_path));
        } else if (kind < 94) {
            p.console.events.push_back(Event::of(Event::Type::resize));
        } else {
            p.console.click(static_cast<int>(any(150)), static_cast<int>(any(45)), any(4) ? 0 : 64 + static_cast<int>(any(2)));
        }
    }
    BadDisk disk;
    disk.random = &random;
    while (!p.console.events.empty()) {
        put(p.settings, Json{{"language", pick(std::vector<std::string>{"en", "ru", "fr"})}, {"online", true}}.dump());
        p.desktop.clipboard = any(2) ? answer() : "из буфера\nвторая строка";
        p.desktop.has_programs = any(3) > 0;
        disk.percent = 0;
        const unsigned percent = any(3) ? 0 : 5;
        Library library(disk, p.data);
        App app(p.console, p.desktop, disk, library, p.settings, any(3) == 0 ? 0 : any(2) ? 8 : 256);
        app.ui.top_folder = p.t.path;
        app.net = any_site(random);
        p.console.look = [&](std::size_t left) {
            p.pictures.push_back(picture(app.ui.screen));
            if (p.pictures.size() > 6) p.pictures.erase(p.pictures.begin());
            if (left > 0 && p.console.events.front().type == Event::Type::resize) {
                p.console.w = 1 + static_cast<int>(any(160));
                p.console.h = 1 + static_cast<int>(any(50));
            }
        };
        disk.percent = percent;
        const std::size_t size = p.console.events.size();
        std::string failed;
        try {
            app.run();
        } catch (const std::exception& e) {
            failed = e.what();
        }
        disk.percent = 0;
        // Only a disk that fails may stop the program.
        if (!failed.empty() && percent == 0) FAIL_CHECK("the program has stopped: " + failed);
        if (p.console.events.size() == size) p.console.events.pop_front();
        p.console.look = {};
        if (file_exists(p.data / "errors.log")) {
            std::string shown;
            for (const std::string& s : p.pictures) shown += s + "\n";
            FAIL(read_file(p.data / "errors.log") + shown);
        }
    }
    Library library(p.disk, p.data);
    CHECK(library.broken().empty());
    CHECK(library.rows().size() + library.cards().removed_ids().size() >= 1);
    for (const auto& row : library.rows()) {
        const auto card = library.get(row.first);
        REQUIRE(card);
        CHECK(is_card(*card));
        CHECK(assessment_of(*card) == card->value("assessment", Json::object()));
    }
    for (const auto& [file, sum] : before) CHECK((!file_exists(file) || sha256(read_file(file)) == sum));
    CHECK(dictionaries_in(p.data / "dictionaries").bad.empty());
    for (const auto& f : std::filesystem::recursive_directory_iterator(p.data)) {
        const std::string name = utf8_of(f.path().filename());
        CHECK_FALSE(name.ends_with(".part"));
    }
    set_language("en");
}
