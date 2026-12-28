#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <set>

#include "bookfolder.h"
#include "dlbook.h"
#include "faulty_disk.h"
#include "program.h"
#include "scan.h"
#include "sha256.h"
#include "zipped.h"

using namespace dorli;

namespace {

std::set<std::string> tree(const Path& folder) {
    std::set<std::string> out;
    std::error_code e;
    for (std::filesystem::recursive_directory_iterator i(folder, e), end; !e && i != end; i.increment(e)) {
        if (!i->is_directory()) {
            std::string name = utf8_of(i->path().lexically_relative(folder));
            std::replace(name.begin(), name.end(), '\\', '/');
            out.insert(name);
        }
    }
    return out;
}
using Names = std::set<std::string>;

struct Shelf {
    Temporary t;
    Disk disk;
    Path from = t.path / path_of("откуда"), own = t.path / path_of("Мои книги");
    Library library{disk, t.path / "data"};
    Shelf() {
        std::filesystem::create_directories(from);
        library.set_folder({utf8_of(from)});
        library.set_book_folder(utf8_of(own));
    }
    Scanner scan() {
        Scanner s(library);
        s.run();
        return s;
    }
    std::vector<std::string> ids() { return library.cards().ids(); }
    CopyResult copy() { return copy_books(library, without_copy(library)); }
    Originals remove() {
        Originals o(library, ids());
        o.remove();
        return o;
    }
    Json card(const std::string& title) {
        for (const auto& row : library.rows()) {
            if (row.second.title == title) return *library.get(row.first);
        }
        FAIL("no card: " << title);
        return {};
    }
};

}  // namespace

TEST_CASE("names that every system accepts") {
    const auto many = [](const char* c, int n) {
        std::string out;
        while (n-- > 0) out += c;
        return out;
    };
    const std::vector<std::pair<std::string, std::string>> names = {
        {"a/b:c?.txt", "a_b_c_.txt"}, {"CON", "_CON"}, {"nul.fb2", "_nul.fb2"}, {"..", ""}, {" x. ", "x"}, {"\U0010dcff", "_"}, {"Contact", "Contact"},
        {"a  \t b", "a _ b"}, {"и\u0306", "й"}, {many("Я", 300), many("Я", 100)}, {many("書", 300), many("書", 66)}};
    for (const auto& [name, safe] : names) CHECK(safe_name(name) == safe);
}

TEST_CASE("copies are exact and nothing is replaced") {
    Shelf s;
    for (const char* n : {"1", "2", "3"}) put(s.from / n / "book.fb2", fb2(std::string("Книга ") + n));
    put(s.from / path_of("Лем С. - Солярис.txt"), "Океан. Океан.");
    put(s.from / "calibre.fb2", fb2("Другое"));
    put(s.from / "calibre.opf", "<package xmlns:dc='http://purl.org/dc/elements/1.1/'><metadata><dc:title>Из calibre</dc:title></metadata></package>");
    put(s.from / "pack.zip", zipped({{"in/a.fb2", fb2("Первая")}, {"in/b.fb2", fb2("Вторая")}}));
    s.scan();
    std::vector<std::string> told;
    const auto ids = without_copy(s.library);
    CHECK(ids.size() == 7);
    const CopyResult made = copy_books(s.library, ids, [&](const std::string& title, std::size_t done, std::size_t total) {
        CHECK(done < total);
        told.push_back(title);
        return true;
    });
    CHECK(told.size() == 7);
    CHECK(std::set(made.copied.begin(), made.copied.end()) == std::set(ids.begin(), ids.end()));
    CHECK(made.failed.empty());
    CHECK(tree(s.own) == Names{"Ким Анна/book.fb2", "Ким Анна/book (2).fb2", "Ким Анна/book (3).fb2", "Ким Анна/calibre.fb2", "Ким Анна/calibre.opf",
                               "Ким Анна/a.fb2", "Ким Анна/b.fb2", "Лем С/Лем С. - Солярис.txt"});
    for (const std::string& id : s.ids()) {
        const Json card = *s.library.get(id);
        const Location first = locations_of(card).at(0);
        CHECK(s.library.is_own(first.path));
        CHECK(has_contents(path_of(first.path), card["files"][0]["sha256"]));
    }
    CHECK(without_copy(s.library).empty());
    const Scanner again = s.scan();
    CHECK(again.added + again.known == 0);
    CHECK(again.changed.empty());
    CHECK(again.missing == 0);
}

TEST_CASE("originals go away and the books stay") {
    Shelf s;
    put(s.from / "a.fb2", fb2("А"));
    put(s.from / "same.fb2", fb2("А"));
    put(s.from / "pack.zip", zipped({{"b.fb2", fb2("Б")}, {"c.fb2", fb2("В")}}));
    s.scan();
    s.copy();
    const Originals o = s.remove();
    CHECK(o.deleted == 3);
    CHECK(o.failed.empty());
    CHECK(o.kept.empty());
    CHECK(tree(s.from).empty());
    for (const std::string& id : s.ids()) {
        const auto places = locations_of(*s.library.get(id));
        REQUIRE(places.size() == 1);
        CHECK(s.library.is_own(places[0].path));
    }
    CHECK(s.scan().missing == 0);
    CHECK(s.library.rows().size() == 3);
}

TEST_CASE("originals that somebody needs are kept") {
    Shelf s;
    put(s.from / "calibre" / "metadata.db", "x");
    put(s.from / "calibre" / "Author" / "Book (1)" / "a.fb2", fb2("А"));
    put(s.from / "mixed.zip", zipped({{"b.fb2", fb2("Б")}, {"photo.jpg", "x"}}));
    put(s.from / "broken.zip", zipped({{"c.fb2", fb2("В")}, {"bad.epub", "x"}}));
    put(s.from / "d.dlbook", make_dlbook({{"note", "слова"}}, "d.fb2", fb2("Г"), {}, true));
    const auto before = tree(s.from);
    s.scan();
    CHECK(s.copy().copied.size() == 4);
    const Originals o = s.remove();
    CHECK(o.paths.empty());
    CHECK(o.kept.at(kept_calibre).size() == 1);
    CHECK(o.kept.at(kept_archive).size() == 2);
    CHECK(o.kept.at(kept_dlbook).size() == 1);
    CHECK(tree(s.from) == before);
}

TEST_CASE("an original stays if anything is wrong") {
    Shelf s;
    for (const char* n : {"a", "b", "c", "d", "e"}) put(s.from / (std::string(n) + ".fb2"), fb2(n));
    put(s.from / "z.zip", zipped({{"z.fb2", fb2("z")}}));
    s.scan();
    s.copy();
    const auto own = [&](const char* title) { return path_of(locations_of(s.card(title)).at(0).path); };
    Originals o(s.library, s.ids());
    CHECK(o.paths.size() == 6);
    put(own("a"), "spoiled");
    std::filesystem::remove(own("b"));
    put(s.from / "c.fb2", fb2("A newer one"));
    std::filesystem::remove(own("e"));                      // the copy is only another name of the original
    std::filesystem::create_hard_link(s.from / "e.fb2", own("e"));
    put(s.from / "z.zip", zipped({{"z.fb2", fb2("z")}, {"new.txt", "came later"}}));
    o.remove();
    CHECK(o.deleted == 1);
    CHECK(o.failed.size() == 5);
    CHECK(tree(s.from) == Names{"a.fb2", "b.fb2", "c.fb2", "e.fb2", "z.zip"});
}

TEST_CASE("a new version of the original takes the place of the copy") {
    Shelf s;
    put(s.from / "a.fb2", fb2("Старая"));
    s.scan();
    s.copy();
    s.library.update(s.ids().at(0), [](Json& card) { return card["note"] = "мысль", true; });
    put(s.from / "a.fb2", fb2("Новая книга"));
    Scanner scan = s.scan();
    REQUIRE(scan.changed.size() == 1);                      // the copy does not hide the question
    const bool keep = GENERATE(true, false);
    scan.resolve(scan.changed[0], keep);
    CHECK(copy_books(s.library, scan.books).copied.size() == 1);
    if (keep) {
        CHECK(s.card("Новая книга")["note"] == "мысль");
        CHECK_FALSE(s.card("Новая книга")["files"][0].contains("old_copies"));
        CHECK(tree(s.own) == Names{"Ким Анна/a (2).fb2"});
    } else {
        CHECK(s.card("Старая")["note"] == "мысль");
        CHECK(tree(s.own) == Names{"Ким Анна/a.fb2", "Ким Анна/a (2).fb2"});
        CHECK(s.scan().missing == 0);
    }
}

TEST_CASE("the books move to another folder") {
    Shelf s;
    put(s.from / "a.fb2", fb2("А"));
    put(s.from / "b.fb2", fb2("Б"));
    put(s.from / "b.opf", "<package/>");
    s.scan();
    s.copy();
    const Path other = s.t.path / "new";
    s.library.set_book_folder(utf8_of(other));
    CHECK(s.copy().copied.size() == 2);
    Originals o(s.library, s.ids(), s.own);
    o.remove();
    CHECK(o.deleted == 2);
    CHECK(std::filesystem::is_empty(s.own));
    CHECK(tree(other) == Names{"Ким Анна/a.fb2", "Ким Анна/b.fb2", "Ким Анна/b.opf"});
    CHECK(tree(s.from).size() == 3);
}

#ifndef _WIN32
TEST_CASE("the same file by another way is not an original") {
    Shelf s;
    put(s.own / "X" / "a.fb2", fb2("А"));
    std::filesystem::create_directory_symlink(s.own, s.t.path / "link");
    s.library.set_folder({utf8_of(s.t.path / "link")});
    s.scan();
    CHECK(s.library.rows().size() == 1);
    CHECK(without_copy(s.library).empty());
    CHECK(s.remove().paths.empty());
    CHECK(tree(s.own) == Names{"X/a.fb2"});
    // a link inside the book folder that leads outside is not a copy
    put(s.t.path / "real.fb2", fb2("Б"));
    std::filesystem::create_symlink(s.t.path / "real.fb2", s.own / "X" / "b.fb2");
    Scanner scan(s.library);
    scan.add_file(s.own / "X" / "b.fb2");
    scan.add_file(s.t.path / "real.fb2");
    CHECK(s.remove().deleted == 0);
    CHECK(file_exists(s.t.path / "real.fb2"));
}
#endif

TEST_CASE("the disk with the book folder is away for a while") {
    Shelf s;
    put(s.from / "a.fb2", fb2("А"));
    s.scan();
    s.copy();
    std::filesystem::rename(s.own, s.t.path / "away");
    CHECK(s.library.is_disconnected());
    CHECK(s.scan().missing == 0);
    std::filesystem::remove(s.from / "a.fb2");
    CHECK(s.scan().missing == 1);
    std::filesystem::rename(s.t.path / "away", s.own);
    CHECK_FALSE(s.library.is_disconnected());
    CHECK(s.scan().missing == 0);
}

// Whatever happens, there is a whole file of every book, and the notes are there.
TEST_CASE("the disk fails or the program is stopped at every step of copying and deleting") {
    using Fault = FaultyDisk::Fault;
    const Fault fault = GENERATE(Fault::killed, Fault::error_once, Fault::full);
    bool finished = false;
    for (int stop = 1; !finished; ++stop) {
        REQUIRE(stop < 500);
        CAPTURE(static_cast<int>(fault), stop);
        const Temporary t;
        const Path from = t.path / "from", own = t.path / "own", data = t.path / "data";
        put(from / "a.fb2", fb2("А"));
        put(from / "a.opf", "<package/>");
        put(from / "two.zip", zipped({{"b.fb2", fb2("Б")}, {"c.fb2", fb2("В")}}));
        {
            Disk disk;
            Library library(disk, data);
            library.set_folder({utf8_of(from)});
            library.set_book_folder(utf8_of(own));
            Scanner(library).run();
            for (const std::string& id : library.cards().ids()) {
                library.update(id, [](Json& card) { return card["note"] = "мысль", true; });
            }
        }
        FaultyDisk disk;
        try {
            Library library(disk, data);
            disk.steps = 0;
            disk.stop = stop;
            disk.fault = fault;
            const auto copied = copy_books(library, without_copy(library)).copied;
            Originals(library, copied).remove();
            finished = disk.steps < stop;
        } catch (const Killed&) {
        } catch (const DiskError&) {
        }
        Disk good;
        Library library(good, data);
        CHECK(library.broken().empty());
        Scanner(library).run();
        REQUIRE(library.rows().size() == 3);
        for (const std::string& id : library.cards().ids()) {
            const Json card = *library.get(id);
            CHECK(card["note"] == "мысль");
            bool whole = false;
            for (const Location& l : locations_of(card)) {
                if (file_exists(path_of(l.path))) whole |= card["files"][0]["sha256"] == sha256(read_book(path_of(l.path), l.member).data);
            }
            CHECK(whole);
        }
        // the next start does the rest
        Originals(library, copy_books(library, without_copy(library)).copied).remove();
        CHECK(without_copy(library).empty());
        if (finished) CHECK(tree(from) == Names{"a.opf"});
    }
}

TEST_CASE("the windows of the book folder") {
    Program p;
    std::filesystem::remove(p.data / "library.json");           // nobody was asked yet
    const Path own = p.t.path / "Dorli Library";
    const auto option = [&](const char* name) { return (*parse_json(read_file(p.data / "library.json"))).value(name, Json()); };

    SECTION("yes, and the originals are deleted") {
        p.run("Enter Enter 'd'", nullptr, {utf8_of(p.books)});
        CHECK(p.showed("The library can keep its own copies"));
        CHECK(p.showed("Delete the originals for good?"));
        CHECK(p.shows("Originals deleted: 3"));
        CHECK(tree(p.books).empty());
        CHECK(tree(own).size() == 3);
        CHECK(option("copy_books") == true);
        CHECK(option("book_folder") == utf8_of(own));

        // the last file of a book goes away with its copy, but not without a question
        p.run("'альфа' M-b 'd' Enter");
        CHECK(tree(own).size() == 3);
        p.run("'альфа' M-b 'd' 'y'");
        CHECK(p.shows("The file is deleted"));
        CHECK(tree(own).size() == 2);
        CHECK(p.cards().size() == 2);

        // to another folder
        p.run("M-l 'o' End Enter '" + utf8_of(p.t.path / "other") + "' Enter Enter Esc");
        CHECK(p.showed("Move the books from the old folder?"));
        CHECK(tree(own).empty());
        CHECK(tree(p.t.path / "other").size() == 2);
        CHECK(option("book_folder") == utf8_of(p.t.path / "other"));
    }
    SECTION("no") {
        p.run("Enter 'n'", nullptr, {utf8_of(p.books)});
        CHECK(option("copy_books") == false);
        put(p.books / "g.fb2", fb2("Гамма"));
        p.run("F2 Enter");
        CHECK_FALSE(p.showed("The library can keep its own copies"));
        // later, by the menu
        p.run("M-l 'o' Enter Enter Enter Esc");
        CHECK(p.showed("Copy the books that are not there yet (4)"));
        CHECK(tree(own).size() == 4);
        CHECK(tree(p.books).size() == 4);
        CHECK(option("copy_books") == false);
    }
    SECTION("not now: asked again the next time") {
        p.run("Enter Esc", nullptr, {utf8_of(p.books)});
        CHECK(option("copy_books").is_null());
        CHECK_FALSE(file_exists(own));
        put(p.books / "g.fb2", fb2("Гамма"));
        p.run("F2 Enter Enter 'n'");
        CHECK(p.showed("The library can keep its own copies"));
        CHECK(tree(own).size() == 1);
        CHECK(option("keep_originals") == true);
    }
}

TEST_CASE("a book in an archive with other files is not deleted with them") {
    Program p;
    put(p.books / "z.zip", zipped({{"z.fb2", fb2("Зима")}, {"photo.jpg", "x"}}));
    p.scan();
    p.run("'зима' M-b 'd'");
    CHECK(p.showed("inside an archive with other files"));
    put(p.books / "a.fb2", "something else now");
    p.run("'альфа' M-b 'd'");
    CHECK(p.showed("may hold another book now"));
    CHECK(tree(p.books).size() == 4);
}
