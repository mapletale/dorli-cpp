#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <random>

#include "drafts.h"
#include "fake_console.h"
#include "faulty_disk.h"
#include "help.h"
#include "sha256.h"
#include "temporary.h"
#include "translation.h"
#include "unicode.h"

using namespace dorli;

namespace {

void put(const Path& file, const std::string& text) {
    Disk disk;
    write_atomic(disk, file, text);
}

std::string fb2(const std::string& title, const std::string& author = "Ким") {
    return "<FictionBook><description><title-info><genre>sf</genre><author><first-name>Анна</first-name><last-name>" + author +
           "</last-name></author><book-title>" + title + "</book-title><annotation><p>О книге " + title +
           "</p></annotation><date>1961</date><lang>ru</lang></title-info></description><body><section><p>Текст " + title +
           "</p></section></body></FictionBook>";
}

// A library with a few books on the disk, and the program with a terminal of its own.
struct Program {
    Temporary t;
    Disk disk;
    FakeConsole console;
    FakeDesktop desktop;
    Path books = t.path / path_of("книги"), data = t.path / "data", settings = t.path / "settings.json";
    std::string last;           // the picture at the end
    std::vector<std::string> pictures;

    Program() {
        put(books / "a.fb2", fb2("Альфа"));
        put(books / "b.fb2", fb2("Бета", "Лем"));
        put(books / "v.fb2", fb2("Вега", "Лем"));
    }
    // Runs until the keys end; the terminal is then closed.
    void run(const std::string& keys, Disk* other = nullptr, const std::vector<std::string>& paths = {}) {
        Library library(other ? *other : disk, data);
        App app(console, desktop, other ? *other : disk, library, settings, 256);
        app.ui.top_folder = t.path;
        console.press(keys);
        pictures.clear();
        console.look = [&](std::size_t) { pictures.push_back(last = picture(app.ui.screen)); };
        app.run(paths);
        console.look = {};
    }
    void scan() { run("Enter", nullptr, {utf8_of(books)}); }
    std::map<std::string, Json> cards() {
        std::map<std::string, Json> out;
        Library library(disk, data);
        for (const auto& row : library.rows()) out[(*library.get(row.first))["meta"]["title"]] = *library.get(row.first);
        return out;
    }
    // A test that fails prints the picture.
    bool shows(const std::string& text) const {
        const bool found = last.find(text) != std::string::npos;
        if (!found) UNSCOPED_INFO(last);
        return found;
    }
    bool showed(const std::string& text) const {
        return std::any_of(pictures.begin(), pictures.end(), [&](const std::string& p) { return p.find(text) != p.npos; });
    }
};

}  // namespace

TEST_CASE("the first scan through the dialogs") {
    Program p;
    p.run("");
    CHECK(p.shows("The library is empty."));
    p.console.press("F2");
    p.console.events.push_back(Event::paste(utf8_of(p.books)));
    p.run("Enter Enter 'y'");
    CHECK(p.shows("New books: 3"));
    p.run("");
    CHECK(p.shows("Альфа"));
    CHECK(p.shows("1 of 3"));
}

TEST_CASE("a field is edited and goes back to what the file says") {
    Program p;
    p.scan();
    p.run("'альфа' F4 Enter 'Моё имя' Enter");
    CHECK(p.shows("* Title"));
    CHECK(p.shows("Моё имя"));
    CHECK(p.cards()["Альфа"]["edits"] == Json{{"title", "Моё имя"}});
    p.run("'моё' F4 Del");
    CHECK(p.cards()["Альфа"]["edits"].empty());
    SECTION("Ctrl+Z gives back a value that was typed over") {
        p.run("'альфа' F4 Enter 'x' C-z C-z Enter");
        CHECK(p.cards()["Альфа"]["edits"].empty());
    }
    SECTION("a list has a semicolon between its values") {
        p.run("'альфа' F4 Down Enter 'Иван Петров;  Анна   Ким; ' Enter");
        CHECK(p.cards()["Альфа"]["edits"]["authors"] == Json::array({"Иван Петров", "Анна Ким"}));
    }
}

TEST_CASE("status, rating and tags of many books") {
    Program p;
    p.scan();
    p.run("C-a F6 Down Enter F7 End Enter C-t 'к чтению' Enter");
    for (const auto& [title, card] : p.cards()) {
        CHECK(card["status"] == "reading");
        CHECK(card["rating"] == 5);
        CHECK(card["tags"] == Json::array({"к чтению"}));
    }
    p.run("'альфа' C-t 'фантастика' Enter Esc Esc C-a C-t");
    CHECK(p.shows("~  фантастика"));
    CHECK(p.shows("√  к чтению"));
    p.run("C-a F4 'q'");
    CHECK(p.showed("Card: 3 books"));
    CHECK(p.showed("<different>"));
    // The tag is renamed in the whole library, then joined with the other one.
    p.run("M-l 't' 'чтен' Enter 'r' 'Потом' Enter Esc");
    CHECK(p.cards()["Бета"]["tags"] == Json::array({"Потом"}));
    p.run("M-l 't' 'фант' Enter 'r' 'Потом' Enter Esc");
    CHECK(p.cards()["Альфа"]["tags"] == Json::array({"Потом"}));
}

TEST_CASE("virtual libraries") {
    Program p;
    p.scan();
    p.run("'бета' C-t 'sf' Enter Esc Esc C-l Down Enter 'sf' Enter Esc Esc Enter");
    CHECK(p.shows("1 of 1"));
    {
        Library library(p.disk, p.data);
        REQUIRE(library.virtual_libraries().size() == 1);
        CHECK(library.virtual_libraries()[0].name == "sf");
        CHECK(library.virtual_libraries()[0].query == "tag:\"=sf\"");
    }
    p.run("");
    CHECK(p.shows("1 of 1"));                       // the open one is remembered
    p.run("Tab Home Down Enter");
    CHECK(p.shows("of 3"));
    p.run("C-l End Enter Enter 'd'");
    Library library(p.disk, p.data);
    CHECK(library.virtual_libraries().empty());
}

TEST_CASE("a book is removed and comes back with its card") {
    Program p;
    p.scan();
    p.run("'бета' F7 End Enter F8 'n'");
    CHECK(p.cards().size() == 3);
    p.run("'бета' F8 'y' Esc");
    CHECK(p.shows("of 2"));
    CHECK(file_exists(p.books / "b.fb2"));
    p.run("C-a F8 'y'");
    CHECK(p.shows("The library is empty."));
    p.run("M-l 'r' 'бета' Enter");
    CHECK(p.shows("1 of 1"));
    CHECK(p.cards()["Бета"]["rating"] == 5);
}

TEST_CASE("letters work in both keyboard layouts") {
    Program p;
    p.scan();
    const std::string language = GENERATE("en", "ru", "fr");
    Settings s;
    s.language = language;
    REQUIRE(s.save(p.disk, p.settings));
    // The same keys, Latin and Russian: the menu Help, About; the button Yes; the filter of the card.
    const std::string about = language == "ru" ? "О программе" : language == "fr" ? "À propos" : "About";
    CHECK(tr("About") == "About");
    p.run("F10");
    CHECK(p.shows(language == "ru" ? "Сканировать" : language == "fr" ? "Scanner les" : "Scan folders"));
    for (const char* q : {"'q'", "'й'"}) {
        p.run(std::string("F4 ") + q);
        CHECK(p.shows("1 "));
        CHECK_FALSE(p.shows(tr("As in the file")));
    }
    for (const char* f : {"'f'", "'а'"}) {
        p.run(std::string("F4 End Up Up Up ") + f);      // Annotation, note, tags, rating
        p.run(std::string("F4 Down Down Down Down ") + f);
        CHECK(p.shows("year:1961"));
    }
    p.run("F8 'y'");
    CHECK(p.cards().size() == 2);
    set_language("en");
}

TEST_CASE("the panels filter the list") {
    Program p;
    p.scan();
    p.console.w = 150;
    p.console.h = 36;
    p.run("");
    CHECK(p.shows("[ Open the card  F4 ]"));
    CHECK(p.shows("- Virtual libraries"));
    CHECK(p.shows("О книге Альфа"));
    p.run("Tab Tab Left Enter");                    // the last link: the genre
    CHECK(p.shows("Filter: genre:\"="));
    p.run("Tab Tab Enter");
    CHECK(p.shows("Book card"));
    // Click the author in the panel, twice: only these books, then all.
    int x = -1, y = -1;
    p.console.look = {};
    {
        Library library(p.disk, p.data);
        App app(p.console, p.desktop, p.disk, library, p.settings, 256);
        p.console.look = [&](std::size_t) {
            for (int row = 1; x < 0 && row < 36; ++row) {
                for (int column = 105; x < 0 && column < 145; ++column) {
                    if (app.ui.screen.at(column, row).text == "А" && app.ui.screen.at(column + 1, row).text == "н") x = column, y = row;
                }
            }
        };
        app.run();
        p.console.look = {};
    }
    REQUIRE(x > 0);
    p.console.click(x, y);
    p.run("");
    CHECK(p.shows("Filter: author:\"=Анна Ким\""));
    CHECK(p.shows("1 of 1"));
    p.console.click(x, y);
    p.console.click(x, y);
    p.run("");
    CHECK(p.shows("of 3"));
}

TEST_CASE("sorting by the mouse") {
    Program p;
    p.scan();
    p.run("");
    p.console.click(30, 1);                         // Title
    p.console.click(30, 1);
    p.run("");
    CHECK(p.last.find("Вега") < p.last.find("Альфа"));
    CHECK(Settings::load(p.settings).sort == "title");
    CHECK(Settings::load(p.settings).sort_reverse);
}

TEST_CASE("a text being typed outlives the terminal") {
    Program p;
    p.scan();
    const auto drafts = [&] { return saved_drafts(p.data / "drafts"); };
    p.run("'бета' M-b 'b' 'Важная мысль'");         // the terminal is closed at once
    REQUIRE(drafts().size() == 1);
    CHECK(drafts()[0].text == "Важная мысль");
    CHECK(p.cards()["Бета"]["note"] == "");
    SECTION("it is offered at the start and saved") {
        p.run("Enter 't' '!' F2");
        CHECK(p.showed("Unsaved texts"));
        CHECK(p.cards()["Бета"]["note"] == "Важная мысль!");
        CHECK(drafts().empty());
    }
    SECTION("later") {
        p.run("Esc");
        CHECK(p.shows("of 3"));
        CHECK(drafts().size() == 1);
    }
    SECTION("closed again and again") {
        p.run("Enter 't'");
        p.run("Enter 't' '?'");
        REQUIRE(drafts().size() == 1);
        CHECK(drafts()[0].text == "Важная мысль?");
    }
    SECTION("the book has been removed meanwhile") {
        p.run("Esc 'бета' F8 'y'");
        p.run("Enter 'c'");
        CHECK(p.desktop.clipboard == "Важная мысль");
        CHECK(drafts().size() == 1);
        p.run("Enter 'd'");
        CHECK(drafts().empty());
    }
    SECTION("a field of one line") {
        p.run("Enter 'd' Esc Esc 'вега' F4 Enter 'Новое имя'");
        REQUIRE(drafts().size() == 1);
        CHECK(drafts()[0].text == "Новое имя");
        p.run("Enter 't' Enter");
        CHECK(p.cards()["Вега"]["edits"]["title"] == "Новое имя");
        CHECK(drafts().empty());
    }
}

TEST_CASE("a text is thrown away only after a question") {
    Program p;
    p.scan();
    p.run("'бета' M-b 'b' 'текст' Esc 'b' F2");
    CHECK(p.cards()["Бета"]["note"] == "текст");
    p.run("'бета' M-b 'b' ' ещё' Esc 't'");
    CHECK(p.cards()["Бета"]["note"] == "текст");
    CHECK(saved_drafts(p.data / "drafts").empty());
    p.run("'бета' M-b 'b' ' ещё' Esc Enter");
    CHECK(p.cards()["Бета"]["note"] == "текст ещё");
}

TEST_CASE("a full disk does not take the text away") {
    Program p;
    p.scan();
    FaultyDisk full;
    bool filled_up = false;
    p.console.look = {};
    // The disk fills up while the text is typed; it is saved when there is room again.
    Library library(full, p.data);
    App app(p.console, p.desktop, full, library, p.settings, 256);
    p.console.press("'бета' M-b 'b' 'Нельзя терять' F2 Enter F2");
    p.console.look = [&](std::size_t left) {
        p.last = picture(app.ui.screen);
        if (left == 3) full.fault = FaultyDisk::Fault::full;
        if (left == 2) {
            filled_up = p.shows("Not saved");
            full.fault = FaultyDisk::Fault::none;
        }
    };
    app.run();
    CHECK(filled_up);
    CHECK(library.find("note:терять").size() == 1);
}

TEST_CASE("a file that has moved is shown to the card") {
    Program p;
    p.scan();
    std::filesystem::rename(p.books / "b.fb2", p.t.path / path_of("другое.fb2"));
    p.run("'бета' M-b 'w' Backspace 'другое.fb2' Enter");
    CHECK(p.shows("The file is found"));
    put(p.books / "a.fb2", fb2("Альфа 2"));
    p.run("'альфа' M-b 'w' 'a.fb2' Enter 'y'");
    CHECK(p.shows("Альфа 2"));
    p.run("'альфа' M-b 'w' 'v.fb2' Enter");
    CHECK(p.shows("another book"));
}

TEST_CASE("facts are read from the file again") {
    Program p;
    p.scan();
    p.run("'бета' F4 Enter 'Своё' Enter");
    put(p.books / "metadata.opf", "<package><metadata><dc:publisher xmlns:dc='x'>Дом</dc:publisher></metadata></package>");
    p.run("C-a M-b 'f'");
    CHECK(p.shows("Read again: 3 of 3"));
    CHECK(p.cards()["Бета"]["edits"]["title"] == "Своё");
    CHECK(p.cards()["Бета"]["meta"]["publisher"] == "Дом");
}

TEST_CASE("a damaged book is reported, the others are added") {
    Program p;
    put(p.books / "bad.epub", "PK\x03\x04");
    p.run("Enter", nullptr, {utf8_of(p.books)});
    CHECK(p.showed("Could not be read: 1"));
    INFO(p.last);
    CHECK(p.shows("damaged file"));
    CHECK(p.cards().size() == 3);
}

TEST_CASE("long work can be stopped") {
    Program p;
    for (int i = 0; i < 120; ++i) put(p.books / ("n" + std::to_string(i) + ".txt"), "Text number " + std::to_string(i) + "\n\nMore.");
    p.run("Stop 'y' Enter", nullptr, {utf8_of(p.books)});
    CHECK(p.showed("Scanning was stopped."));
    p.run("F2 Enter");
    CHECK(p.shows("of 123"));
    p.run("C-a F7 End Enter Stop 'y'");
    const auto rated = [&] {
        Library library(p.disk, p.data);
        return library.find("rating:5").size();
    };
    CHECK(rated() >= 1);
    CHECK(rated() < 123);
    p.run("C-a F7 End Enter Stop 'n'");
    CHECK(rated() == 123);
}

TEST_CASE("the windows fit every size in every language") {
    Program p;
    p.scan();
    const std::string language = GENERATE("en", "ru", "fr");
    Settings s;
    s.language = language;
    REQUIRE(s.save(p.disk, p.settings));
    for (const auto& [w, h] : {std::pair{1, 1}, {10, 3}, {20, 5}, {24, 6}, {40, 12}, {80, 24}, {120, 40}, {200, 60}}) {
        p.console.w = w;
        p.console.h = h;
        p.run("F1 PgDn End Esc F2 Enter Esc F3 Down Esc F4 PgDn End Home Enter Esc F1 Esc Esc F5 Esc F6 Esc F7 Esc F8 Esc "
              "F10 Right Right Right Right Esc C-t 'a' Esc Esc C-l End Up Enter Esc Esc M-b 'b' 'x' Esc Esc Esc Tab Down Tab Tab");
        CHECK(p.cards().size() == 3);
        if (w < 40 || h < 12) continue;
        // Nothing is written over the frame of a window.
        for (const std::string& shown : p.pictures) {
            CHECK(shown.find("%s") == std::string::npos);
            CHECK(shown.find("%d") == std::string::npos);
        }
    }
    set_language("en");
}

TEST_CASE("the help is not wider than 72 columns") {
    std::vector<int> headings;
    for (const auto& language : languages()) {
        set_language(language.first);
        int count = 0;
        const std::string text = help_text();
        for (std::size_t i = 0; i < text.size();) {
            const std::size_t end = std::min(text.find('\n', i), text.size());
            const std::string line = text.substr(i, end - i);
            CHECK(text_width(line) <= 72);
            count += line.starts_with("## ");
            i = end + 1;
        }
        headings.push_back(count);
    }
    CHECK(headings == std::vector<int>(3, headings[0]));
    set_language("en");
}

TEST_CASE("random keys do not stop the program or spoil the library", "[random]") {
    Program p;
    p.scan();
    p.run("C-a C-t 'один' Enter 'два' Enter Esc Esc");
    const std::vector<std::string> keys = {
        "Up",  "Down", "Left",  "Right", "PgUp", "PgDn", "Home", "End",  "Enter", "Enter", "Enter", "Esc",  "Esc",  "Esc",
        "Tab", "S-Tab", "Ins",  "Del",   "Backspace", "F1", "F2", "F3",  "F4",    "F5",    "S-F5",  "F6",   "F7",   "F8",
        "F10", "C-a",  "C-t",   "C-l",   "C-b",  "C-e",  "C-z",  "C-y",  "C-v",   "C-u",   "C-k",   "M-l",  "M-b",  "M-i",
        "M-v", "M-h",  "C-s",   "C-Home", "C-End", "S-Down", "C-Left", "C-Right"};
    const std::vector<std::string> letters = {"a", "y", "n", "s", "d", "r", "t", "f", " ", "ф", "ы", "е", "н", "Ё", "漢", "🙂", "\"", ":", "(", "-", "é", "1"};
    // DORLI_SEEDS=2000 is a long run by hand.
    static const Path wanted = environment("DORLI_SEEDS");
    static const unsigned count = wanted.empty() ? 12 : static_cast<unsigned>(std::stoul(wanted.string()));
    const unsigned seed = GENERATE(range(1U, count + 1));
    INFO("seed " << seed);
    std::mt19937 random(seed);
    const auto any = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    p.desktop.clipboard = "из буфера\nвторая строка";
    for (int i = 0; i < 1500; ++i) {
        const std::size_t kind = any(20);
        if (kind < 12) {
            p.console.events.push_back(Event::key(keys[any(keys.size())]));
        } else if (kind < 17) {
            p.console.events.push_back(Event::character(letters[any(letters.size())]));
        } else if (kind == 17) {
            p.console.events.push_back(Event::paste("вставка\n\tстрока"));
        } else if (kind == 18) {
            p.console.events.push_back(Event::of(Event::Type::resize));
        } else {
            p.console.click(static_cast<int>(any(150)), static_cast<int>(any(45)), any(4) ? 0 : 64 + static_cast<int>(any(2)));
        }
    }
    // The size changes together with the events; a program that has been left is started again.
    while (!p.console.events.empty()) {
        Library library(p.disk, p.data);
        App app(p.console, p.desktop, p.disk, library, p.settings, any(3) == 0 ? 0 : any(2) ? 8 : 256);
        app.ui.top_folder = p.t.path;
        p.console.look = [&](std::size_t left) {
            if (left > 0 && p.console.events.front().type == Event::Type::resize) {
                p.console.w = 1 + static_cast<int>(any(160));
                p.console.h = 1 + static_cast<int>(any(50));
            }
        };
        const std::size_t before = p.console.events.size();
        app.run();
        if (p.console.events.size() == before) p.console.events.pop_front();
        p.console.look = {};
    }
    CHECK_FALSE(file_exists(p.data / "errors.log"));
    // Every book is still somewhere, in the library or among the removed ones, and can be read.
    Library library(p.disk, p.data);
    CHECK(library.broken().empty());
    CHECK(library.rows().size() + library.cards().removed_ids().size() >= 3);
    for (const char* name : {"a.fb2", "b.fb2", "v.fb2"}) CHECK(file_exists(p.books / name));
    set_language("en");
}
