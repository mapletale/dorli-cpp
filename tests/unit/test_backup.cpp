#include "backup.h"
#include "dictionaries.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <set>

#include "faulty_disk.h"
#include "json.h"
#include "program.h"
#include "zipped.h"

using namespace dorli;

namespace {

Json note(const std::string& id, const std::string& comment, const std::string& changed) {
    const Json place = {{"chapter", 0}, {"block", 0}, {"start", 0}, {"end", 5}, {"exact", "Текст"}};
    return {{"id", id},       {"created", ""},         {"changed", changed}, {"chapter", ""},
            {"percent", 1.5}, {"color", "blue"},       {"comment", comment}, {"parts", Json::array({place})}};
}

// The files of a folder with their contents.
std::map<std::string, std::string> tree(const Path& folder) {
    std::map<std::string, std::string> out;
    for (const auto& x : std::filesystem::recursive_directory_iterator(folder)) {
        if (x.is_regular_file()) out[utf8_of(x.path().lexically_relative(folder))] = read_file(x.path());
    }
    return out;
}

std::map<std::string, std::string> cards_in(const Path& data) {
    auto out = tree(data / "books");
    for (const auto& [name, text] : tree(data / "removed")) out["removed/" + name] = text;
    Json library = *parse_json(read_file(data / "library.json"));
    library.erase("copy_books");            // the choice of this computer is not brought to another library
    out["library.json"] = dump_json(library);
    return out;
}

std::string id_of(Library& library, const std::string& title) {
    const auto found = library.find("title:\"" + title + "\"");
    REQUIRE(found.size() == 1);
    return found[0]->id;
}

// Three books: one with everything a user can write, one removed, one untouched.
void write_library(Program& p) {
    p.scan();
    Library library(p.disk, p.data);
    library.update(id_of(library, "Альфа"), [](Json& card) {
        card["edits"]["title"] = "Своё имя";
        card["tags"] = {"ёж", "sf"};
        card["note"] = "О книге: «да»";
        card["rating"] = 4;
        card["status"] = "finished";
        card["opened"] = "2025-05-01T00:00:00Z";
        card["position"] = {{"chapter", 0}, {"block", 0}, {"start", 3}, {"percent", 40}};
        card["highlights"] = Json::array({note("1", "первая", "2025-01-01T00:00:00Z")});
        card["from the future"] = "остаётся";
        return true;
    });
    library.remove(id_of(library, "Вега"));
    library.set_virtual({"Ежи", "tag:ёж"});
}

template <class Action>
std::string error_of(Action action) {
    try {
        action();
    } catch (const LibraryError& e) {
        return e.what();
    }
    return "";
}

}  // namespace

TEST_CASE("a backup has all the cards, and an empty library takes them back as they were") {
    Program p;
    write_library(p);
    const Path file = p.t.path / path_of("копия.zip"), empty = p.t.path / "empty";
    {
        Library library(p.disk, p.data);
        const auto result = back_up(library, file);
        REQUIRE(result);
        CHECK(result->books == 2);
        CHECK(result->unread.empty());
        CHECK(result->size == static_cast<std::int64_t>(read_file(file).size()));
    }
    for (const bool folder : {false, true}) {
        const auto before = tree(p.data);
        {
            Library library(p.disk, empty);
            OtherLibrary other(folder ? p.data : file, library);
            CHECK(other.books() == 2);
            CHECK(other.created().empty() == folder);
            ImportResult r = import_cards(library, other);
            CHECK((r.fresh == 2 && r.changed == 0 && r.same == 0 && r.whole && r.unread.empty()));
            CHECK((r.folders == 1 && r.virtual_libraries == 1));
            CHECK(r.saved.empty());
            CHECK(library.find("tag:ёж title:\"Своё имя\" rating:4").size() == 1);
            r = import_cards(library, other);
            CHECK((r.fresh == 0 && r.changed == 0 && r.same == 2));
            CHECK((r.folders == 0 && r.virtual_libraries == 0));
            CHECK(file_exists(r.saved));
        }
        CHECK(cards_in(empty) == cards_in(p.data));
        CHECK(tree(p.data) == before);
        std::filesystem::remove_all(empty);
    }
}

TEST_CASE("cards that are here stay, and the others fill the gaps") {
    Program p;
    write_library(p);
    const Path other_data = p.t.path / "other";
    std::filesystem::copy(p.data, other_data, std::filesystem::copy_options::recursive);
    std::string id;
    {
        Library library(p.disk, p.data);
        id = id_of(library, "Своё имя");
        library.update(id, [](Json& card) {
            card["edits"] = {{"title", "Моё"}};
            card["tags"] = {"мой"};
            card["note"] = "Моё мнение";
            card["rating"] = 2;
            card["status"] = "new";
            card["opened"] = "2025-04-01T00:00:00Z";
            card["position"]["percent"] = 10;
            card["highlights"] = Json::array({note("1", "исправлена", "2025-02-01T00:00:00Z"), note("2", "вторая", "")});
            card.erase("from the future");
            return true;
        });
        Library theirs(p.disk, other_data);
        theirs.update(id, [](Json& card) {
            card["edits"]["series"] = "Серия";
            card["highlights"].push_back(note("3", "третья", ""));
            card["files"].push_back(card["files"][0]);
            card["files"][1]["sha256"] = std::string(64, 'a');
            card["files"][1]["locations"][0]["path"] = "/there/a.fb2";
            card["files"][0]["locations"].push_back({{"path", "/there/b.fb2"}, {"member", ""}, {"size", 1}, {"mtime", 2}});
            return true;
        });
    }
    Library library(p.disk, p.data);
    OtherLibrary other(other_data, library);
    const ImportResult r = import_cards(library, other);
    CHECK((r.fresh == 0 && r.changed == 1 && r.same == 1));
    const Json card = *library.get(id);
    CHECK(card["edits"]["title"] == "Моё");
    CHECK(card["edits"]["series"] == "Серия");
    CHECK(card["tags"] == Json({"мой", "ёж", "sf"}));
    CHECK(card["note"] == "Моё мнение\n\nО книге: «да»");
    CHECK(card["rating"] == 2);
    CHECK(card["status"] == "finished");
    CHECK(card["opened"] == "2025-05-01T00:00:00Z");
    CHECK(card["position"]["percent"] == 40);       // the later reading
    CHECK(card["from the future"] == "остаётся");
    REQUIRE(card["highlights"].size() == 3);
    CHECK(card["highlights"][0]["comment"] == "исправлена");
    CHECK(card["highlights"][2]["comment"] == "третья");
    CHECK(card["files"].size() == 2);
    CHECK(card["files"][0]["locations"].size() == 2);
    CHECK(import_cards(library, other).same == 2);

    // The library as it was is in the backup.
    const Path old = p.t.path / "old";
    Library before(p.disk, old);
    OtherLibrary saved(r.saved, before);
    import_cards(before, saved);
    CHECK(before.get(id).value()["note"] == "Моё мнение");
}

TEST_CASE("removed books stay removed, and a saved search with another meaning gets another name") {
    Program p;
    write_library(p);
    const Path file = p.t.path / "b.zip";
    Library library(p.disk, p.data);
    back_up(library, file);
    library.remove(id_of(library, "Бета"));
    library.restore(library.cards().removed_ids()[0] == library.cards().removed_ids().back() ? "" : [&] {
        for (const std::string& id : library.cards().removed_ids()) {
            if (card_text(library.cards().get_removed(id)->data, "title") == "Вега") return id;
        }
        return std::string();
    }());
    library.set_virtual({"Ежи", "tag:другие"});
    OtherLibrary other(file, library);
    const ImportResult r = import_cards(library, other);
    CHECK((r.fresh == 0 && r.same == 1 && r.removed == 1 && r.virtual_libraries == 1));
    CHECK(library.find("Бета").empty());
    CHECK(library.find("Вега").size() == 1);
    REQUIRE(library.virtual_libraries().size() == 2);
    CHECK(library.virtual_libraries()[1].name == "Ежи (2)");
    CHECK(library.virtual_libraries()[1].query == "tag:ёж");
}

TEST_CASE("the disk fails or the program is stopped at every step of a restore") {
    using Fault = FaultyDisk::Fault;
    Program p;
    write_library(p);
    const Path file = p.t.path / "b.zip", data = p.t.path / "restored", start = p.t.path / "start";
    {
        Library library(p.disk, p.data);
        back_up(library, file);
        Library other(p.disk, start);
        p.disk.make_dirs(start / "removed");
        library.update(id_of(library, "Бета"), [](Json& card) { return card["note"] = "прежняя", true; });
        OtherLibrary from(p.data, other);
        import_cards(other, from);
        other.remove(id_of(other, "Своё имя"));
    }
    const auto fresh = cards_in(p.data).size() ? [&] {
        const Path clean = p.t.path / "clean";
        Library library(p.disk, clean);
        OtherLibrary other(file, library);
        restore_cards(library, other);
        return cards_in(clean);
    }() : std::map<std::string, std::string>();
    const auto old = cards_in(start);
    CHECK(old != fresh);
    int undone = 0, finished = 0;
    for (const Fault fault : {Fault::killed, Fault::error_once}) {
        for (int stop = 1;; ++stop) {
            CAPTURE(static_cast<int>(fault), stop);
            std::filesystem::remove_all(data);
            std::filesystem::copy(start, data, std::filesystem::copy_options::recursive);
            FaultyDisk disk;
            bool stopped = false;
            {
                Library library(disk, data);
                OtherLibrary other(file, library);
                disk.steps = 0;
                disk.stop = stop;
                disk.fault = fault;
                try {
                    restore_cards(library, other);
                } catch (const Killed&) {
                    stopped = true;
                } catch (const DiskError&) {        // the program goes on with one library or the other
                    stopped = true;
                    disk.fault = Fault::none;
                    CHECK(library.rows().size() == library.cards().ids().size());
                    CHECK(library.rows().size() > 0);
                }
                disk.fault = Fault::none;
            }
            const Library library(p.disk, data);
            CHECK(library.broken().empty());
            const auto now = cards_in(data);
            CHECK((now == old || now == fresh));
            CHECK_FALSE(file_exists(data / "restoring" / "ready"));
            if (!stopped) {
                CHECK(now == fresh);
                break;
            }
            ++(now == old ? undone : finished);
        }
    }
    CHECK(undone > 20);
    CHECK(finished > 5);
}

TEST_CASE("the disk fails at every step of a backup") {
    Program p;
    write_library(p);
    const Path file = p.t.path / "b.zip";
    for (int stop = 1;; ++stop) {
        CAPTURE(stop);
        put(file, "old");
        FaultyDisk disk;
        Library library(disk, p.data);
        disk.steps = 0;
        disk.stop = stop;
        disk.fault = FaultyDisk::Fault::error_once;
        try {
            back_up(library, file);
            break;
        } catch (const DiskError&) {
        }
        CHECK(read_file(file) == "old");
        CHECK_FALSE(file_exists(p.t.path / "b.zip.part"));
    }
    CHECK(read_file(file).starts_with("PK"));
}

TEST_CASE("work that is stopped changes nothing, or keeps what is done") {
    Program p;
    write_library(p);
    const Path file = p.t.path / "b.zip";
    Library library(p.disk, p.data);
    REQUIRE(back_up(library, file));
    const auto before = cards_in(p.data);
    for (std::size_t last = 0; last < 12; ++last) {
        std::size_t calls = 0;
        const auto stop = [&](std::size_t, std::size_t) { return ++calls <= last; };
        const Path other_file = p.t.path / "c.zip";
        if (!back_up(library, other_file, stop)) CHECK_FALSE(file_exists(other_file));
        CHECK_FALSE(file_exists(p.t.path / "c.zip.part"));
        std::filesystem::remove(other_file);
        calls = 0;
        OtherLibrary other(file, library);
        if (!restore_cards(library, other, stop)) CHECK_FALSE(file_exists(p.data / "restoring"));
        CHECK(cards_in(p.data) == before);
        CHECK(library.rows().size() == 2);
        calls = 0;
        import_cards(library, other, stop);
        CHECK(cards_in(p.data) == before);
    }
}

TEST_CASE("files that are not a good backup") {
    Program p;
    write_library(p);
    Library library(p.disk, p.data);
    const Path file = p.t.path / "b.zip";
    const auto why = [&](const std::string& data) {
        put(file, data);
        return error_of([&] { OtherLibrary other(file, library); });
    };
    const std::string head = R"({"dorlib_backup": 1, "created": "x"})", format = R"({"format": 1})";
    const std::string first = "dorlib-backup.json", second = "library/library.json";
    CHECK(why("not a ZIP archive").starts_with("damaged file: "));
    CHECK(why("").starts_with("damaged file: "));
    CHECK(why(zipped({{"a.fb2", "x"}})) == "this is not a backup of a library");
    CHECK(why(zipped({{first, "[]"}, {second, format}})).starts_with("damaged file: "));
    CHECK(why(zipped({{first, "{}"}, {second, format}})).starts_with("damaged file: "));
    CHECK(why(zipped({{first, head}})).starts_with("damaged file: "));
    CHECK(why(zipped({{first, head}, {second, "{"}})).starts_with("damaged file: "));
    CHECK(why(zipped({{first, R"({"dorlib_backup": 2})"}, {second, format}})) == "the library was made by a newer version of the program");
    CHECK(why(zipped({{first, head}, {second, R"({"format": 2})"}})) == "the library was made by a newer version of the program");
    CHECK(error_of([&] { OtherLibrary other(p.books, library); }) == "there is no library in this folder");
    CHECK(error_of([&] { OtherLibrary other(p.data, library); }) == "this is the library that is open now");

    // Damaged cards are told about and the others are taken. No name leads out of the folder.
    const std::string good = read_file(p.data / "books" / list_files(p.data / "books")[0]);
    const std::string id = (*parse_json(good))["id"];
    put(file, zipped({{first, head},
                      {second, R"({"format": 1, "folders": [7, {"path": 5}, {"path": "/no/such"}], "virtual": [{"name": "x"}, 3]})"},
                      {"library/books/" + id + ".json", good},
                      {"library/books/0123.json", "{\"id\": \"0123\"}"},
                      {"library/books/other.json", good},
                      {"library/books/../../x.json", good},
                      {"library/books/a/b.json", good}}));
    const Path fresh = p.t.path / "fresh";
    Library other_library(p.disk, fresh);
    OtherLibrary other(file, other_library);
    ImportResult r = import_cards(other_library, other);
    CHECK(r.fresh == 1);
    CHECK(r.unread == std::vector<std::string>{"0123", "other"});
    CHECK((r.folders == 0 && r.virtual_libraries == 0));
    // A restore keeps them as they are.
    restore_cards(other_library, other);
    CHECK(other_library.broken().size() == 2);
    CHECK(read_file(fresh / "books" / "0123.json") == "{\"id\": \"0123\"}");
    CHECK_FALSE(file_exists(p.t.path / "x.json"));
}

TEST_CASE("the windows of the backup") {
    Program p;
    p.run("M-l 'b'");
    CHECK(p.shows("The library is empty."));
    write_library(p);
    const Path file = p.t.path / path_of("моя копия.zip");
    p.run("M-l 'b' 'b' '" + utf8_of(file) + "' Enter");
    CHECK(p.shows("The backup is ready and checked."));
    CHECK(p.shows("Books: 2"));
    // The book itself is not written over.
    const std::string book = read_file(p.books / "b.fb2");
    p.run("M-l 'b' 'b' '" + utf8_of(p.books / "b.fb2") + "' Enter 'y'");
    CHECK(p.shows("file of the book itself"));
    CHECK(read_file(p.books / "b.fb2") == book);

    const auto before = cards_in(p.data);
    p.run("'бета' M-b 's' Down Enter");
    CHECK(cards_in(p.data) != before);
    const std::string choose = "M-l 'c' End Up Enter '" + utf8_of(file) + "' Enter ";
    p.run(choose + "Esc");
    CHECK(cards_in(p.data) != before);
    p.run(choose + "'r' 'n'");
    CHECK(cards_in(p.data) != before);
    p.run(choose + "'a'");
    CHECK(p.shows("Nothing new in the cards: 2"));
    CHECK(cards_in(p.data) != before);
    p.run(choose + "'r' 'y'");
    CHECK(p.shows("The library as it was is saved here:"));
    CHECK(cards_in(p.data) == before);

    std::filesystem::remove_all(p.data);
    p.run(choose + "Enter");
    CHECK(p.shows("New books: 2"));
    p.run("");
    CHECK(p.shows("Своё имя"));
    CHECK(cards_in(p.data) == before);

    put(file, "PK");
    p.run(choose);
    CHECK(p.shows("damaged file"));
}

namespace {

// Every book of the library that lies in a file with the right contents.
std::set<std::string> whole_books(const Path& data) {
    Disk disk;
    const Library library(disk, data);
    CHECK(library.broken().empty());
    std::set<std::string> out;
    BookSource source;
    for (const auto& row : library.rows()) {
        const Json card = *library.get(row.first);
        for (const Json& f : card["files"]) {
            if (source.find(f)) out.insert(row.second.title);
        }
    }
    return out;
}

using Titles = std::set<std::string>;

// A library with a book in an archive, one with facts beside it and one that is gone; and its backup with the books.
struct FullBackup {
    Program p;
    Path file = p.t.path / "full.zip", data = p.t.path / "other", own = p.t.path / path_of("Мои книги");
    FullBackup() {
        put(p.books / "a.opf", "<package/>");
        put(p.books / "z.zip", zipped({{"in/zima.fb2", fb2("Зима")}}));
        write_library(p);
        std::filesystem::remove(p.books / "b.fb2");
        Library library(p.disk, p.data);
        const auto result = back_up(library, file, {}, true);
        REQUIRE(result);
        CHECK(result->books == 3);
        CHECK(result->files == 2);          // the removed book is not the library's own file
        CHECK(result->missing == std::vector<std::string>{"Бета"});
    }
    void other_computer() const { std::filesystem::rename(p.books, p.t.path / "away"); }
};

}  // namespace

TEST_CASE("a backup with the books brings them to another computer") {
    FullBackup b;
    b.other_computer();
    const bool replace = GENERATE(true, false);
    {
        Library library(b.p.disk, b.data);
        OtherLibrary other(b.file, library);
        CHECK(other.with_files());
        CHECK(other.files_size() > 0);
        if (replace) {
            const auto r = restore_cards(library, other, {}, b.own);
            REQUIRE(r);
            CHECK(r->files == 2);
            CHECK(r->missing == std::vector<std::string>{"Бета"});
        } else {
            const ImportResult r = import_cards(library, other, {}, b.own);
            CHECK(r.files == 2);
            CHECK(r.missing == std::vector<std::string>{"Бета"});
            CHECK(import_cards(library, other, {}, b.own).files == 0);
        }
        CHECK(library.book_folder() == utf8_of(b.own));
        CHECK(library.rows().size() == 3);
        CHECK(library.find("missing:yes").size() == 1);
        CHECK(library.find("tag:ёж title:\"Своё имя\" rating:4").size() == 1);
    }
    CHECK(whole_books(b.data) == Titles{"Зима", "Своё имя"});
    CHECK(tree(b.own).size() == 3);         // with the facts of one
}

TEST_CASE("books that are in place are not taken out of the backup") {
    FullBackup b;
    const auto books = tree(b.p.books);
    Library library(b.p.disk, b.p.data);
    OtherLibrary other(b.file, library);
    const auto r = restore_cards(library, other, {}, b.own);
    REQUIRE(r);
    CHECK(r->files == 0);
    CHECK_FALSE(file_exists(b.own));
    CHECK(library.book_folder().empty());
    CHECK(tree(b.p.books) == books);
}

TEST_CASE("the books of a removed card are saved if only the library has them") {
    Program p;
    p.scan();
    Library library(p.disk, p.data);
    library.set_book_folder(utf8_of(p.t.path / "own"));
    copy_books(library, without_copy(library));
    library.remove(id_of(library, "Вега"));
    std::filesystem::remove_all(p.books);
    const Path file = p.t.path / "b.zip", data = p.t.path / "other", own = p.t.path / "new own";
    CHECK(back_up(library, file, {}, true)->files == 3);
    std::filesystem::remove_all(p.t.path / "own");
    Library there(p.disk, data);
    OtherLibrary other(file, there);
    CHECK(restore_cards(there, other, {}, own)->files == 3);
    const auto removed = there.cards().removed_ids();
    REQUIRE(removed.size() == 1);
    CHECK(there.restore(removed[0]));
    CHECK(there.find("missing:yes").empty());
}

TEST_CASE("a damaged or evil book in a backup") {
    FullBackup b;
    b.other_computer();
    std::vector<std::pair<std::string, std::string>> files;
    {
        Zip zip(Zip::OnDisk{b.file});
        for (const auto& item : zip.items()) {
            std::string name = item.member, data = zip.read_item(item);
            if (name.ends_with("zima.fb2")) data += "x";                        // other contents than the backup says
            if (name.ends_with("/a.fb2")) name = "files/../../../evil.fb2";
            if (name == "dorlib-backup.json") {
                const std::string old = "files/Ким Анна/a.fb2";
                const std::size_t at = data.find(old);
                REQUIRE(at != data.npos);
                data.replace(at, old.size(), "files/../../../evil.fb2");
            }
            files.emplace_back(name, data);
        }
    }
    put(b.file, zipped(files));
    {
        Library library(b.p.disk, b.data);
        OtherLibrary other(b.file, library);
        const auto r = restore_cards(library, other, {}, b.own);
        CHECK(r->files == 1);
        CHECK(r->missing.size() == 2);          // told about, and all the cards are here
        CHECK(library.rows().size() == 3);
    }
    CHECK(whole_books(b.data) == Titles{"Своё имя"});
    CHECK(tree(b.own).contains(utf8_of(path_of("Ким Анна") / "evil.fb2")));
}

TEST_CASE("the disk fails or the program is stopped at every step with the books") {
    using Fault = FaultyDisk::Fault;
    FullBackup b;
    b.other_computer();
    const Fault fault = GENERATE(Fault::killed, Fault::error_once, Fault::full);
    const bool replace = GENERATE(true, false);
    for (int stop = 1;; ++stop) {
        REQUIRE(stop < 500);
        CAPTURE(static_cast<int>(fault), replace, stop);
        std::filesystem::remove_all(b.data);
        std::filesystem::remove_all(b.own);
        bool finished = false;
        {
            FaultyDisk disk;
            Library library(disk, b.data);
            disk.steps = 0;
            disk.stop = stop;
            disk.fault = fault;
            try {
                OtherLibrary other(b.file, library);
                if (replace) {
                    restore_cards(library, other, {}, b.own);
                } else {
                    import_cards(library, other, {}, b.own);
                }
                finished = true;
            } catch (const Killed&) {
            } catch (const DiskError&) {
            }
            disk.fault = Fault::none;
        }
        // Once more, and all is there.
        {
            Library library(b.p.disk, b.data);
            CHECK(library.broken().empty());
            OtherLibrary other(b.file, library);
            import_cards(library, other, {}, b.own);
            CHECK(library.rows().size() == 3);
        }
        CHECK(whole_books(b.data) == Titles{"Зима", "Своё имя"});
        CHECK(tree(b.own).size() <= 4);         // no second copies
        if (finished) break;
    }
}

TEST_CASE("the disk fails at every step of a backup with the books") {
    FullBackup b;
    const std::string good = read_file(b.file);
    for (int stop = 1;; ++stop) {
        CAPTURE(stop);
        put(b.file, "old");
        FaultyDisk disk;
        Library library(disk, b.p.data);
        disk.steps = 0;
        disk.stop = stop;
        disk.fault = FaultyDisk::Fault::error_once;
        try {
            back_up(library, b.file, {}, true);
            break;
        } catch (const DiskError&) {
        }
        CHECK(read_file(b.file) == "old");
        CHECK_FALSE(file_exists(b.p.t.path / "full.zip.part"));
    }
    CHECK(read_file(b.file).size() == good.size());
}

TEST_CASE("the windows of a backup with the books") {
    FullBackup b;
    std::filesystem::remove(b.file);
    b.p.run("M-l 'b' Enter '" + utf8_of(b.file) + "' Enter Enter");
    CHECK(b.p.showed("The backup is ready and checked."));
    CHECK(b.p.shows("Books without a file: 1"));
    b.other_computer();
    std::filesystem::remove_all(b.p.data);
    b.p.run("M-l 'c' End Up Enter '" + utf8_of(b.file) + "' Enter Enter");
    CHECK(b.p.showed("The archive has the books too"));
    CHECK(b.p.showed("Taken out of the archive: 2"));
    CHECK(whole_books(b.p.data) == Titles{"Зима", "Своё имя"});
    CHECK(tree(b.p.t.path / "Dorli Library").size() == 3);
}

TEST_CASE("an archive with more files than the old form of ZIP can count") {
    std::string whole;
    ZipWriter writer([&](std::string_view bytes) { whole += bytes; });
    constexpr std::size_t count = 70000;
    for (std::size_t n = 0; n < count; ++n) writer.add("файл " + std::to_string(n), n % 1000 ? "" : std::string(5000, 'x'), n % 2000 == 0);
    writer.finish();
    Zip zip(whole);
    const auto items = zip.items();
    REQUIRE(items.size() == count);
    CHECK(items.back().member == "файл 69999");
    CHECK(zip.read(U"файл 69000") == std::string(5000, 'x'));
    CHECK(zip.read(U"файл 68000") == std::string(5000, 'x'));
}

TEST_CASE("large files are packed when it helps") {
    std::string noise(3 << 20, ' ');
    std::uint32_t state = 1;
    for (char& c : noise) c = static_cast<char>((state = state * 1664525 + 1013904223) >> 24);
    const std::string text(3 << 20, 'x');
    std::string whole;
    ZipWriter writer([&](std::string_view bytes) { whole += bytes; });
    writer.add("noise", noise);
    CHECK(whole.size() > noise.size());
    writer.add("text", text);
    writer.finish();
    CHECK(whole.size() < noise.size() + 100000);
    Zip zip(whole);
    CHECK(zip.read(U"noise") == noise);
    CHECK(zip.read(U"text") == text);
}

TEST_CASE("dictionaries go with a full backup") {
    Program p;
    write_library(p);
    const Path folder = p.data / "dictionaries", there = p.t.path / "other";
    std::string dictionary;
    {
        put(p.t.path / "eng-rus.dsl", "#NAME \"Мой\"\n#INDEX_LANGUAGE \"English\"\n#CONTENTS_LANGUAGE \"Russian\"\n\ncat\n\tкот\n");
        dictionary = utf8_of(add_dictionary(p.disk, folder, p.t.path / "eng-rus.dsl").file.filename());
    }
    put(folder / "bad.sqlite", "not a dictionary");
    put(folder / "new.sqlite.tmp", "unfinished");
    const Path file = p.t.path / "full.zip", cards = p.t.path / "cards.zip";
    Library library(p.disk, p.data);
    REQUIRE(back_up(library, file, {}, true)->dictionaries_left_out.empty());
    REQUIRE(back_up(library, cards));
    Library mine(p.disk, there);
    CHECK(OtherLibrary(cards, mine).dictionaries().empty());
    OtherLibrary other(file, mine);
    REQUIRE(other.dictionaries().size() == 2);
    const bool replace = GENERATE(true, false);
    const auto take = [&] { return replace ? restore_cards(mine, other)->dictionaries : import_cards(mine, other).dictionaries; };
    const auto first = take();
    CHECK(first.fresh == 1);
    CHECK(first.failed == std::vector<std::string>{"bad.sqlite"});
    const auto found = dictionaries_in(there / "dictionaries");
    REQUIRE(found.good.size() == 1);
    CHECK(found.bad.empty());
    CHECK(found.good[0].look_up("cats").at(0).text == "кот");
    CHECK(tree(there / "dictionaries").size() == 1);

    put(there / "dictionaries" / path_of(dictionary), "mine");
    CHECK(take().fresh == 0);
    CHECK(read_file(there / "dictionaries" / path_of(dictionary)) == "mine");
}

TEST_CASE("names of dictionaries in a backup cannot lead out of their folder") {
    Program p;
    write_library(p);
    const Path file = p.t.path / "full.zip";
    Library library(p.disk, p.data);
    back_up(library, file);
    std::vector<ZipFile> files;
    {
        Zip zip(Zip::OnDisk{file});
        for (const auto& i : zip.items()) files.push_back({i.member, zip.read_item(i)});
    }
    for (const char* name : {"../../evil.sqlite", "a/b.sqlite", "..\\evil.sqlite", "C:evil.sqlite", ".sqlite", "good.sqlite"}) {
        files.push_back({std::string("library/dictionaries/") + name, "x"});
    }
    put(file, make_zip(files));
    CHECK(OtherLibrary(file, library).dictionaries() == std::vector<std::string>{"good.sqlite"});
}

TEST_CASE("books of one archive are read one after another") {
    Program p;
    std::vector<std::pair<std::string, std::string>> one, two;
    for (int n = 0; n < 20; ++n) {
        one.emplace_back(std::to_string(n) + ".fb2", fb2("Первый " + std::to_string(n)));
        two.emplace_back(std::to_string(n) + ".fb2", fb2("Второй " + std::to_string(n)));
    }
    put(p.books / "one.zip", zipped(one));
    put(p.books / "two.zip", zipped(two));
    p.scan();
    Library library(p.disk, p.data);
    const auto changes = [&](const std::vector<std::string>& ids) {
        int n = 0;
        std::string last;
        for (const std::string& id : ids) {
            const std::string now = (*library.get(id))["files"][0]["locations"][0]["path"];
            n += now != last;
            last = now;
        }
        return n;
    };
    const auto ids = library.cards().ids(), sorted = library.in_order_of_files(ids);
    CHECK(changes(ids) > 5);
    CHECK(changes(sorted) == 5);        // three files and two archives
    CHECK(std::set(ids.begin(), ids.end()) == std::set(sorted.begin(), sorted.end()));
    CHECK(library.in_order_of_files({"unknown"}) == std::vector<std::string>{"unknown"});

    // Another computer gets them in the same order.
    REQUIRE(back_up(library, p.t.path / "all.zip", {}, true));
    Library empty(p.disk, p.t.path / "other");
    const OtherLibrary other(p.t.path / "all.zip", empty);
    std::vector<std::string> there;
    for (const auto& item : other.items()) there.push_back(item.id);
    CHECK(there == sorted);
}
