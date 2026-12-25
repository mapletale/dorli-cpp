#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <random>

#include "drafts.h"
#include "faulty_disk.h"
#include "notes.h"
#include "pages.h"
#include "program.h"
#include "sha256.h"
#include "translation.h"

using namespace dorli;

namespace {

std::string section(const std::string& title, const std::string& paragraphs) {
    return "<section><title><p>" + title + "</p></title>" + paragraphs + "</section>";
}

// Three chapters with numbered paragraphs, a footnote and a link to a site.
std::string long_book(const std::string& word = "Абзац") {
    std::string body;
    for (int c = 1; c <= 3; ++c) {
        std::string text;
        for (int i = 1; i <= 40; ++i) {
            text += "<p>" + word + " " + std::to_string(c * 100 + i) + " про лису, которая бежала домой через тёмный лес.</p>";
        }
        if (c == 1) text = "<p>Лиса<a l:href=\"#n1\" type=\"note\">[1]</a> и «ёлка», см. <a l:href=\"http://example.org/a\">сайт</a>.</p>" + text;
        body += section("Глава " + std::to_string(c), text);
    }
    return "<FictionBook xmlns:l=\"http://www.w3.org/1999/xlink\"><description><title-info><author><first-name>Анна</first-name>"
           "<last-name>Ким</last-name></author><book-title>Лиса</book-title></title-info></description><body>" +
           body + "</body><body name=\"notes\"><section id=\"n1\"><title><p>1</p></title><p>Рыжий зверь.</p></section></body></FictionBook>";
}

struct Reading : Program {
    Reading() {
        for (const char* name : {"a.fb2", "b.fb2", "v.fb2"}) std::filesystem::remove(books / name);
        put(books / path_of("лиса.fb2"), long_book());
        scan();
    }
    Json card() { return cards().begin()->second; }
    std::vector<Json> notes() { return notes_of(card()); }
};

}  // namespace

TEST_CASE("a book is read from the place where it was left") {
    Reading p;
    p.run("Enter");
    CHECK(p.shows("Анна Ким - Лиса"));
    CHECK(p.card()["status"] == "reading");
    p.run("Enter PgDn PgDn PgDn PgDn");             // and the terminal is closed
    const std::string page = p.last;
    CHECK(p.card()["position"]["chapter"].get<int>() >= 0);
    CHECK(p.card()["position"]["parser"] == parser_version);
    p.run("Enter");
    CHECK(p.last == page);
    SECTION("another size of the window and back") {
        p.console.w = 130;
        p.run("Enter Esc");
        p.console.w = 80;
        p.run("Enter");
        CHECK(p.last == page);
    }
    SECTION("the list of the last books") {
        p.run("F9 Enter");
        CHECK(p.last == page);
    }
    SECTION("the end of the book") {
        p.run("Enter End Esc Enter");
        CHECK(p.card()["status"] == "finished");
        CHECK(p.card()["position"]["percent"] == 100.0);
    }
    SECTION("the text of the file has changed") {
        put(p.books / path_of("лиса.fb2"), long_book());
        const std::string quote = p.card()["position"]["exact"];
        put(p.books / path_of("лиса.fb2"), long_book() + " ");
        p.run("Enter");
        CHECK(p.shows("the file has changed"));
        p.run("F2 's' Enter");
        CHECK(p.cards().size() == 1);
    }
}

TEST_CASE("moving in a book") {
    Reading p;
    p.run("Enter Tab 'глава 3' Enter");
    CHECK(p.shows("Глава 3"));
    p.run("Enter Home Tab 'глава 2' Enter 'u'");
    CHECK(p.shows("Анна Ким"));
    CHECK_FALSE(p.shows("Глава 2"));
    p.run("Enter 'g' '50%' Enter");
    CHECK((p.shows("Глава 2")));
    p.run("Enter 'п'");                             // "g" in the Russian layout
    CHECK(p.shows("Go to page"));
    p.run("Enter Home '/' 'АБЗАЦ 215 про' Enter");
    CHECK(p.shows("Абзац 215"));
    p.run("Enter Home '/' 'темный ЛЕС' Enter 'N' 'N' 'Т'");
    CHECK(p.shows("тёмный лес"));
    p.run("Enter End '/' 'елка' Enter");
    CHECK(p.shows("Search wrapped to the start of the book"));
    p.run("Enter '/' 'нет такого' Enter");
    CHECK(p.shows("Not found: нет такого"));
    p.run("Enter Home PgDn 'u'");
    CHECK(p.shows("There is nowhere to go back to"));
}

TEST_CASE("footnotes and links") {
    Reading p;
    p.run("Enter Home PgDn 'f' Enter");
    CHECK(p.shows("Рыжий зверь."));
    p.run("Enter Home PgDn 'f' Enter 'g'");
    CHECK(p.shows("Рыжий зверь."));
    p.run("Enter Home PgDn 'f' Down Enter Enter");
    CHECK(p.desktop.clipboard == "http://example.org/a");
    p.run("Enter Home PgDn Enter Enter");           // the word under the cursor has the footnote
    CHECK(p.shows("Рыжий зверь."));
}

TEST_CASE("highlights and comments") {
    Reading p;
    p.run("Enter Home PgDn Enter Right Right '2'");
    REQUIRE(p.notes().size() == 1);
    CHECK(p.notes()[0]["color"] == "green");
    CHECK(quote_of(p.notes()[0]) == "ёлка");
    CHECK(p.notes()[0]["chapter"] == "Глава 1");
    SECTION("the same keys change it") {
        p.run("Enter Home PgDn Enter Right Right '5' 'c' 'Дерево' F2");
        REQUIRE(p.notes().size() == 1);
        CHECK(p.notes()[0]["color"] == "orange");
        CHECK(p.notes()[0]["comment"] == "Дерево");
        CHECK(p.shows("* Дерево"));
        p.run("Enter Home PgDn Enter Right Right Del Enter");       // the answer is No unless it is changed
        CHECK(p.notes().size() == 1);
        p.run("Enter Home PgDn Enter Right Right Del 'y'");
        CHECK(p.notes().empty());
    }
    SECTION("a selection over paragraphs") {
        p.run("Enter Home PgDn Enter Down S-Down S-Down 'с' 'Два абзаца' F2");
        REQUIRE(p.notes().size() == 2);
        CHECK(p.notes()[1]["comment"] == "Два абзаца");
        CHECK(p.notes()[1]["parts"].size() >= 2);
        CHECK(p.notes()[1]["color"] == "green");                    // the last one
    }
    SECTION("a comment on a paragraph") {
        p.run("Enter Home PgDn Enter Down 'c' 'Весь абзац' F2");
        REQUIRE(p.notes().size() == 2);
        CHECK(p.notes()[1]["color"] == "");
        CHECK(quote_of(p.notes()[1]).starts_with("Абзац 101"));
        CHECK(p.shows("* "));
    }
    SECTION("nothing is kept without a text") {
        p.run("Enter Home PgDn Enter Down 'c' F2");
        CHECK(p.notes().size() == 1);
        p.run("Enter Home PgDn Enter Down 'c' 'x' Esc 't'");
        CHECK(p.notes().size() == 1);
    }
    SECTION("copying") {
        p.run("Enter Home PgDn Enter Right Right 'y'");
        CHECK(p.desktop.clipboard == "“ёлка”\n— Анна Ким, Лиса");
        p.run("Enter Home PgDn Enter Down S-Right C-c");
        CHECK(p.desktop.clipboard == "Абзац 101");
    }
    SECTION("the menu does the same") {
        p.run("Enter Home PgDn Enter Down Enter Down Enter End Enter");
        REQUIRE(p.notes().size() == 2);
        CHECK(p.notes()[1]["color"] == "purple");
    }
}

TEST_CASE("bookmarks") {
    Reading p;
    p.run("Enter Home 'b' 'Начало' Enter");
    REQUIRE(p.notes().size() == 1);
    CHECK(is_bookmark(p.notes()[0]));
    CHECK(p.notes()[0]["name"] == "Начало");
    p.run("Enter Tab 'глава 3' Enter 'b' Enter");
    REQUIRE(p.notes().size() == 2);
    CHECK(first_place(p.notes()[1]).chapter == 2);
    p.run("Enter Tab 'глава 3' Enter 'b' 'y'");
    CHECK(p.notes().size() == 1);
}

TEST_CASE("the list of notes") {
    Reading p;
    p.run("Enter Home PgDn Enter Right Right '2' Esc Tab 'глава 3' Enter Enter Right '4' 'c' 'Третья' F2 Esc 'b' 'Метка' Enter Home");
    REQUIRE(p.notes().size() == 3);
    const auto position = p.card()["position"];
    p.run("C-n");
    CHECK(p.shows("3 / 3"));
    CHECK(p.last.find("ёлка") < p.last.find("Третья"));
    p.run("C-n 'трет'");
    CHECK(p.shows("1 / 3"));
    p.run("C-n Tab");
    CHECK(p.shows("Метка"));
    CHECK(p.shows("1 / 3"));
    SECTION("a note is looked at, the place of reading stays") {
        p.run("C-n 'трет' Enter");
        CHECK(p.shows("Глава 3"));
        CHECK(p.card()["position"] == position);
        p.run("C-n 'трет' Enter Esc Esc");
        CHECK(p.card()["position"] == position);
    }
    SECTION("changes in the list") {
        p.run("C-n 'трет' F4 ' заметка' F2 F6 Home Enter");
        CHECK(p.notes()[2]["comment"] == "Третья заметка");
        CHECK(p.notes()[2]["color"] == "yellow");
        p.run("C-n 'трет' Del 'y'");
        CHECK(p.notes().size() == 2);
        p.run("C-n F3 'О книге' F2");
        CHECK(p.card()["note"] == "О книге");
        CHECK(p.shows("On the whole book: О книге"));
    }
    SECTION("of all the books") {
        p.run("M-i 'n' 'трет' Enter");
        CHECK(p.shows("Глава 3"));
    }
    SECTION("saved as Markdown") {
        const std::string file = utf8_of(p.t.path / path_of("заметки.md"));
        p.run("C-n F2 '" + file + "' Enter");
        const std::string text = read_file(p.t.path / path_of("заметки.md"));
        CHECK(text.starts_with("# Лиса\n\nАнна Ким\n\n## Глава 1\n\n> ёлка\n\n*green, "));
        CHECK(text.find("Третья\n") != std::string::npos);
        CHECK(text.find("**Bookmark**: Метка") != std::string::npos);
        p.run("C-n 'трет' F2 '" + file + "' Enter Enter Esc");         // not replaced without a yes
        CHECK(read_file(p.t.path / path_of("заметки.md")) == text);
        p.run("C-n F2 '" + utf8_of(p.books / path_of("лиса.fb2")) + "' Enter 'y'");
        CHECK(read_file(p.books / path_of("лиса.fb2")) == long_book());
    }
}

TEST_CASE("notes move to the new text of a book") {
    Reading p;
    p.run("Enter Home PgDn Enter Down Down '3' 'c' 'Моя мысль' F2");
    REQUIRE(p.notes().size() == 1);
    const std::string quote = quote_of(p.notes()[0]);
    std::string text = long_book();
    text.insert(text.find("<p>Лиса"), "<p>Предисловие, которого не было.</p>");
    put(p.books / path_of("лиса.fb2"), text);
    p.run("F2 's' Enter");
    REQUIRE(p.cards().size() == 1);
    p.run("C-n Enter");
    CHECK(p.shows("* Моя мысль"));
    put(p.books / path_of("лиса.fb2"), long_book("Глупость"));
    p.run("F2 's' Enter Esc Esc Enter 'l'");
    CHECK(p.shows("Моя мысль"));                    // its place may be lost, but the note is not
}

TEST_CASE("a comment being typed outlives the terminal") {
    Reading p;
    const auto drafts = [&] { return saved_drafts(p.data / "drafts"); };
    p.run("Enter Home PgDn Enter Down S-Right 'c' 'Важная мысль'");
    REQUIRE(drafts().size() == 1);
    CHECK(p.notes().empty());
    SECTION("a new one is saved in its place") {
        p.run("Enter 't' '!' F2");
        CHECK(p.showed("Лиса, Comment"));
        REQUIRE(p.notes().size() == 1);
        CHECK(p.notes()[0]["comment"] == "Важная мысль!");
        CHECK(quote_of(p.notes()[0]) == "Абзац 101");
        CHECK(drafts().empty());
    }
    SECTION("a change of an old one") {
        p.run("Enter 't' F2 C-n F4 ' и ещё'");
        CHECK(p.notes()[0]["comment"] == "Важная мысль");
        REQUIRE(drafts().size() == 1);
        p.run("Enter 't' F2");
        REQUIRE(p.notes().size() == 1);
        CHECK(p.notes()[0]["comment"] == "Важная мысль и ещё");
    }
    SECTION("its note was deleted meanwhile") {
        p.run("Enter 't' F2 C-n F4 ' и ещё'");
        p.run("Esc C-n Del 'y'");
        CHECK(p.notes().empty());
        p.run("Enter 'c'");
        CHECK(p.desktop.clipboard == "Важная мысль и ещё");
    }
}

TEST_CASE("a full disk does not take a comment away") {
    Reading p;
    FaultyDisk full;
    Library library(full, p.data);
    App app(p.console, p.desktop, full, library, p.settings, 256);
    bool told = false;
    p.console.press("Enter Home PgDn Enter Down 'c' 'Нельзя терять' F2 Enter F2");
    p.console.look = [&](std::size_t left) {
        p.last = picture(app.ui.screen);
        if (left == 3) full.fault = FaultyDisk::Fault::full;
        if (left == 2) {
            told = p.shows("Not saved");
            full.fault = FaultyDisk::Fault::none;
        }
    };
    app.run();
    p.console.look = {};
    CHECK(told);
    REQUIRE(notes_of(*library.get(library.rows().begin()->first)).size() == 1);
}

TEST_CASE("a highlight on a full disk does not close the book") {
    Reading p;
    FaultyDisk full;
    Library library(full, p.data);
    App app(p.console, p.desktop, full, library, p.settings, 256);
    p.console.press("Enter Home PgDn Enter Down '1' Enter '1'");
    p.console.look = [&](std::size_t left) {
        p.last = picture(app.ui.screen);
        full.fault = left == 2 || left == 3 ? FaultyDisk::Fault::full : FaultyDisk::Fault::none;
    };
    app.run();
    p.console.look = {};
    CHECK(p.shows("Глава 1"));
    CHECK(notes_of(*library.get(library.rows().begin()->first)).size() == 1);
}

TEST_CASE("the mouse in a book") {
    Reading p;
    p.console.press("Enter Home PgDn");
    const auto find_text = [&](const std::string& text) {
        for (std::size_t y = 0, at = 0; at < p.last.size(); ++y) {
            const std::size_t end = p.last.find('\n', at);
            const std::string row = p.last.substr(at, end - at);
            if (const std::size_t i = row.find(text); i != row.npos) return std::pair(columns_of(from_utf8(row.substr(0, i))), static_cast<int>(y));
            at = end + 1;
        }
        return std::pair(-1, -1);
    };
    p.run("");
    const auto [x, y] = find_text("Абзац 101");
    REQUIRE(x > 0);
    const auto mouse = [&](int mx, int my, bool pressed, bool moved) {
        Event e = Event::of(Event::Type::mouse);
        e.mouse = {mx, my, 0, pressed, moved};
        p.console.events.push_back(e);
    };
    SECTION("dragging selects") {
        p.console.press("Enter Home PgDn");
        mouse(x, y, true, false);
        mouse(x + 3, y, true, true);
        mouse(x + 8, y, true, true);
        mouse(x + 8, y, false, false);
        p.run("'1'");
        REQUIRE(p.notes().size() == 1);
        CHECK(quote_of(p.notes()[0]) == "Абзац 101");
    }
    SECTION("the sides turn the pages") {
        p.console.press("Enter Home PgDn");
        p.console.click(78, 20);
        p.run("");
        CHECK_FALSE(p.shows("Абзац 101 "));
        p.console.press("Enter Home PgDn");
        p.console.click(78, 20);
        p.console.click(1, 20);
        p.run("");
        CHECK(p.shows("Абзац 101 "));
    }
    SECTION("a footnote opens") {
        p.run("Enter Home PgDn");
        const auto [nx, ny] = find_text("Лиса[1]");
        p.console.press("Enter Home PgDn");
        p.console.click(nx + 5, ny);
        p.run("");
        CHECK(p.shows("Рыжий зверь."));
    }
}

TEST_CASE("the reader fits every size in every language") {
    Reading p;
    p.run("Enter Home PgDn Enter Down '3' 'c' 'Мысль' F2 'b' Enter");
    const std::string language = GENERATE("en", "ru", "fr");
    Settings s;
    s.language = language;
    s.justify = language == "fr";
    REQUIRE(s.save(p.disk, p.settings));
    for (const auto& [w, h] : {std::pair{1, 1}, {10, 3}, {20, 5}, {24, 6}, {40, 12}, {80, 24}, {120, 40}, {200, 60}}) {
        p.console.w = w;
        p.console.h = h;
        p.run("Enter Home PgDn PgDn PgUp Tab Down Esc 'g' Esc '/' 'лиса' Enter 'N' F1 End Esc 'f' Esc Esc '1' '2' '0' '+' '-' "
              "Enter S-Down S-PgDn Down Up Left Right Home End Enter Esc Esc 'c' 'x' Esc Esc Esc 'l' Tab Down F1 Esc F4 Esc Esc Esc Esc Esc");
        CHECK(p.cards().size() == 1);
        CHECK(p.notes().size() == 2);
        for (const std::string& shown : p.pictures) {
            CHECK(shown.find("%s") == std::string::npos);
            CHECK(shown.find("%d") == std::string::npos);
        }
    }
    set_language("en");
}

TEST_CASE("random keys in a book", "[random]") {
    static const Path wanted = environment("DORLI_SEEDS");
    static const unsigned count = wanted.empty() ? 12 : static_cast<unsigned>(std::stoul(wanted.string()));
    const unsigned seed = GENERATE(range(1U, count + 1));
    std::mt19937 random(seed);
    Reading p;
    const std::vector<std::string> keys = {
        "Up", "Down", "Left", "Right", "PgUp", "PgDn", "Home", "End", "Enter", "Enter", "Enter", "Esc", "Esc", "Tab", "S-Tab", "Del",
        "Backspace", "F1", "F2", "F3", "F4", "F6", "F7", "S-F7", "F9", "S-Up", "S-Down", "S-Left", "S-Right", "S-PgDn", "S-End", "C-Home",
        "C-End", "C-c", "C-f", "C-l", "M-Left", "C-n", "C-z", "C-s"};
    const std::vector<std::string> typed = {"b", "c", "f", "g", "h", "j", "l", "n", "N", "u", "v", "y", "/", "+", "-", "1", "2", "3", "6",
                                            "0", " ", "с", "и", "ё", "50%", "лиса", "x"};
    const auto pick = [&](const auto& from) { return from[static_cast<std::size_t>(random()) % from.size()]; };
    std::string sent;
    for (int i = 0; i < 250; ++i) sent += random() % 3 ? pick(keys) + " " : "'" + pick(typed) + "' ";
    INFO(sent);
    const auto resize = [&] {
        p.console.w = 1 + static_cast<int>(random() % 160);
        p.console.h = 1 + static_cast<int>(random() % 50);
    };
    for (int part = 0; part < 3; ++part) {
        resize();
        p.run("Enter " + sent);
        CHECK_FALSE(p.showed("Something went wrong"));
        CHECK(p.cards().size() == 1);
        CHECK(sha256(read_file(p.books / path_of("лиса.fb2"))) == sha256(long_book()));
        for (const Json& n : p.notes()) CHECK(is_note(n));
    }
}
