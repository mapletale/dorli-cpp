#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdlib>
#include <fstream>

#include "archive.h"
#include "books.h"
#include "faulty_disk.h"
#include "scan.h"
#include "sha256.h"
#include "temporary.h"
#include "zipped.h"

using namespace dorli;

namespace {

std::string fb2(const std::string& title, const std::string& text = "Текст.") {
    return "<?xml version='1.0' encoding='utf-8'?><FictionBook><description><title-info><author><first-name>Анна</first-name>"
           "<last-name>Ким</last-name></author><book-title>" + title + "</book-title></title-info></description><body><section><p>" +
           text + "</p></section></body></FictionBook>";
}

struct Shelf {
    Temporary data, books;
    Disk disk;
    Library library{disk, data.path};
    Shelf() { library.set_folder({utf8_of(books.path), true}); }

    Path put(const std::string& name, const std::string& contents) {
        const Path path = books.path / path_of(name);
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << contents;
        return path;
    }
    Scanner scan() {
        Scanner s(library);
        s.run();
        CHECK(s.complete);
        return s;
    }
    std::string titles() const { return titles_of(library); }
    static std::string titles_of(const Library& library) {
        std::string out;
        for (const Row* r : library.find("", Order::title)) out += r->title + ";";
        return out;
    }
};

}  // namespace

TEST_CASE("books are found in folders and archives") {
    Shelf shelf;
    shelf.put("a/p.fb2", fb2("Ёлка"));
    shelf.put("two.zip", zipped({{"a.fb2", fb2("One")}, {"b.fb2", fb2("Two")}, {"readme.txt", "x"}, {"__MACOSX/a.fb2", "x"}}));
    shelf.put("three.fb2.zip", zipped({{"c.fb2", fb2("Three")}}));
    shelf.put("bad.epub", "PK\3\4");
    shelf.put("bad.zip", "PK\3\4 garbage");
    shelf.put("nothing.fb2.zip", "");
    shelf.put("backup.zip", zipped({{"dorlib-backup.json", "{}"}, {"a.fb2", fb2("Not this")}}));
    shelf.put("photo.jpg", "x");
    shelf.put(".hidden/h.fb2", fb2("Hidden"));
    const Scanner first = shelf.scan();
    CHECK(shelf.titles() == "One;Three;Two;Ёлка;");
    CHECK(first.added == 4);
    CHECK(first.problems.size() == 3);
    const Scanner again = shelf.scan();
    CHECK(again.added + again.known == 0);
    CHECK(again.problems.size() == 3);          // told again, though the files are not read again
}

TEST_CASE("old archives do not say in what encoding the names are") {
    // a name in CP866, as archives of the nineties have it
    std::string data = zipped({{"XXXXX.fb2", fb2("Книга")}});
    for (std::size_t at; (at = data.find("XXXXX")) != data.npos;) data.replace(at, 5, "\x8A\xAD\xA8\xA3\xA0");
    for (const auto& [sign, flags] : {std::pair("PK\1\2", 8), std::pair("PK\3\4", 6)}) data[data.find(sign) + flags + 1] = 0;
    Shelf shelf;
    const Path path = shelf.put("old.zip", data);
    const auto items = Zip(Zip::OnDisk{path}).items();
    REQUIRE(items.size() == 1);
    CHECK(items[0].name == "Книга.fb2");
    shelf.scan();
    CHECK(shelf.titles() == "Книга;");
    CHECK(read_book(path, items[0].member).data == fb2("Книга"));
    CHECK_THROWS_AS(read_book(path, "other"), BookError);
}

TEST_CASE("a moved file keeps its card, a changed one asks") {
    Shelf shelf;
    const Path file = shelf.put("a.fb2", fb2("Old"));
    const std::string id = [&] { return shelf.scan().books.at(0); }();
    shelf.library.update(id, [](Json& card) {
        card["note"] = "моё";
        return true;
    });
    std::filesystem::rename(file, shelf.books.path / "b.fb2");
    CHECK(shelf.scan().missing == 0);
    CHECK((*shelf.library.get(id))["files"][0]["locations"].size() == 1);
    shelf.put("b.fb2", fb2("New", "Другой текст, длиннее."));
    Scanner s = shelf.scan();
    REQUIRE(s.changed.size() == 1);
    CHECK(shelf.titles() == "Old;");            // nothing happens without an answer
    const bool keep = GENERATE(true, false);
    s.resolve(s.changed[0], keep);
    CHECK(shelf.titles() == (keep ? "New;" : "New;Old;"));
    CHECK((*shelf.library.get(id))["note"] == "моё");
    CHECK(shelf.scan().changed.empty());
    CHECK(shelf.scan().missing == (keep ? 0u : 1u));
}

TEST_CASE("a removed book does not come back by itself") {
    Shelf shelf;
    const Path file = shelf.put("a.fb2", fb2("A"));
    const std::string id = shelf.scan().books.at(0);
    shelf.library.remove(id);
    std::filesystem::rename(file, shelf.books.path / "b.fb2");
    shelf.scan();
    CHECK(shelf.titles().empty());
    Scanner s(shelf.library);
    s.add_file(shelf.books.path / "b.fb2");
    CHECK(s.restored == 1);
    CHECK(shelf.titles() == "A;");
    CHECK_THROWS_AS(s.add_file(shelf.put("a.xls", "x")), BookError);
    CHECK_THROWS_AS(s.add_file(shelf.books.path / "nothing.fb2"), DiskError);
}

TEST_CASE("a scan can be stopped and goes on later") {
    Shelf shelf;
    std::vector<std::pair<std::string, std::string>> many;
    for (int i = 0; i < 6; ++i) many.push_back({std::to_string(i) + ".fb2", fb2("T" + std::to_string(i))});
    shelf.put("many.zip", zipped(many));
    const Path gone = shelf.put("z.fb2", fb2("Z"));
    shelf.scan();
    CHECK(shelf.library.rows().size() == 7);
    std::filesystem::remove(gone);
    many.push_back({"new.fb2", fb2("New")});
    many.push_back({"new2.fb2", fb2("New2")});
    shelf.put("many2.zip", zipped(many));
    Scanner s(shelf.library);
    s.run([](const Scanner::Progress& p) { return p.path.find("new2") == p.path.npos; });
    CHECK_FALSE(s.complete);
    CHECK(shelf.library.find("missing:yes").empty());
    CHECK(shelf.library.find("new").size() == 1);
    CHECK(shelf.scan().missing == 1);
    CHECK(shelf.library.find("new").size() == 2);
}

TEST_CASE("the program is stopped, or the disk fails, at every step of a scan") {
    using Fault = FaultyDisk::Fault;
    const Fault fault = GENERATE(Fault::killed, Fault::error_once, Fault::full);
    CAPTURE(static_cast<int>(fault));
    const Temporary books;
    const auto write = [&](const char* name, const std::string& data) {
        std::ofstream(books.path / name, std::ios::binary) << data;
    };
    write("a.zip", zipped({{"1.fb2", fb2("One")}, {"2.fb2", fb2("Two")}, {"3.fb2", fb2("Three")}}));
    write("b.fb2", fb2("Four"));
    write("c.fb2", fb2("Removed"));
    bool finished = false;
    for (int stop = 1; !finished; ++stop) {
        REQUIRE(stop < 500);
        CAPTURE(stop);
        const Temporary data;
        std::string noted, removed;
        {
            Disk disk;
            Library library(disk, data.path);
            library.set_folder({utf8_of(books.path), true});
            Scanner s(library);
            s.add_file(books.path / "b.fb2");
            s.add_file(books.path / "c.fb2");
            noted = s.books.at(0);
            removed = s.books.at(1);
            for (const std::string& id : {noted, removed}) {
                library.update(id, [](Json& card) {
                    card["note"] = "my words";
                    card["files"][0]["locations"][0]["path"] = "/moved from here.fb2";
                    return true;
                });
            }
            library.remove(removed);
        }
        FaultyDisk disk;
        try {
            Library library(disk, data.path);
            disk.steps = 0;
            disk.stop = stop;
            disk.fault = fault;
            Scanner s(library);
            s.add_file(books.path / "c.fb2");
            Scanner(library).run();
            finished = disk.steps < stop;
        } catch (const Killed&) {
        } catch (const DiskError&) {
        }
        Disk good;
        Library library(good, data.path);
        CHECK(library.broken().empty());
        Scanner(library).add_file(books.path / "c.fb2");
        Scanner s(library);
        s.run();
        CHECK(s.problems.empty());
        CHECK(Shelf::titles_of(library) == "Four;One;Removed;Three;Two;");
        CHECK(library.find("note:words").size() == 2);
        // A second copy of the card may be left among the removed ones; it does not come back as another book.
        for (const std::string& id : library.cards().removed_ids()) CHECK_FALSE(library.restore(id));
    }
}

TEST_CASE("the files of books never change") {
    Shelf shelf;
    const Path a = shelf.put("a.fb2", fb2("A")), z = shelf.put("z.zip", zipped({{"b.fb2", fb2("B")}, {"c.fb2", fb2("C")}}));
    const std::string before = sha256(read_file(a)) + sha256(read_file(z));
    shelf.scan();
    std::vector<std::string> ids;
    for (const auto& row : shelf.library.rows()) ids.push_back(row.first);
    for (const std::string& id : ids) {
        shelf.library.update(id, [](Json& card) {
            set_card_value(card, "title", "x");
            return true;
        });
        shelf.library.remove(id);
        CHECK(shelf.library.restore(id));
    }
    shelf.scan();
    CHECK(sha256(read_file(a)) + sha256(read_file(z)) == before);
}

#ifndef _WIN32
TEST_CASE("a pipe is not read, and a loop of links ends") {
    Shelf shelf;
    REQUIRE(std::system(("mkfifo '" + (shelf.books.path / "pipe.fb2").string() + "'").c_str()) == 0);
    std::filesystem::create_directory_symlink(shelf.books.path, shelf.books.path / "again");
    shelf.put("a.fb2", fb2("A"));
    shelf.scan();
    CHECK(shelf.titles() == "A;");
}
#endif

#ifdef __linux__
TEST_CASE("a file name that is no text") {
    Shelf shelf;
    const std::string name = "\xCA\xED\xE8\xE3\xE0.fb2";
    std::ofstream(shelf.books.path / name, std::ios::binary) << fb2("A");
    shelf.scan();
    CHECK(shelf.scan().known == 0);
    REQUIRE(shelf.titles() == "A;");
    const Json card = *shelf.library.get(shelf.library.rows().begin()->first);
    const Location place = location_of(card["files"][0]["locations"][0]);
    CHECK(path_of(place.path) == shelf.books.path / name);
    CHECK(read_book(path_of(place.path)).data == fb2("A"));
    CHECK(shelf.library.find("missing:yes").empty());
}
#endif

TEST_CASE("books that other programs open get a card") {
    Shelf shelf;
    shelf.put("Лем - Солярис.pdf", "%PDF-1.4");
    shelf.put("b.DJVU", "AT&TFORM....");
    shelf.put("c.rtf", "{\\rtf1{\\info{\\title Rich}}}");
    shelf.put("d.pdf", "not a PDF");
    shelf.put("e.zip", zipped({{"inside.pdf", "%PDF-1.4"}}));
    const Scanner s = shelf.scan();
    CHECK(s.added == 3);
    CHECK(shelf.titles() == "b;Rich;Солярис;");
    REQUIRE(s.problems.size() == 1);
    CHECK(s.problems[0].reason == "the contents do not match the file type");
    // Without text files RTF and DOC are left out too.
    CHECK(is_wanted("a.pdf", false));
    CHECK_FALSE(is_wanted("a.rtf", false));
}
