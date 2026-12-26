#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "assessment.h"
#include "dlbook.h"
#include "faulty_disk.h"
#include "program.h"
#include "sha256.h"
#include "zipped.h"

using namespace dorli;

namespace {

struct Shelf {
    Temporary t;
    Disk disk;
    Library library{disk, t.path / "data"};
    Scanner add(const std::string& name, const std::string& contents) {
        put(t.path / path_of(name), contents);
        Scanner s(library);
        s.add_file(t.path / path_of(name));
        return s;
    }
    Json card() { return *library.get(library.rows().begin()->first); }
};

Json anchor(int block) { return {{"chapter", 0}, {"block", block}, {"start", 0}, {"end", 5}, {"exact", "Текст"}}; }
Json highlight(const std::string& id, const std::string& comment, const std::string& changed = "2026-01-01T00:00:00Z") {
    return {{"id", id}, {"created", changed}, {"changed", changed}, {"chapter", ""}, {"percent", 1.5},
            {"color", "green"}, {"comment", comment}, {"parts", Json::array({anchor(0)})}};
}
Json mine(const std::string& note) {
    return {{"meta", {{"title", "Книга"}, {"authors", {"Анна Ким"}}, {"sort", {"Ким Анна"}}}},
            {"edits", {{"series", "Цикл"}}},
            {"status", "reading"},
            {"rating", 4},
            {"tags", {"дача"}},
            {"note", note},
            {"position", {{"chapter", 0}, {"block", 0}, {"start", 2}, {"percent", 33.3}}},
            {"bookmarks", Json::array()},
            {"highlights", {highlight("a", "мой комментарий")}},
            {"files", {{{"locations", {{{"path", "/home/secret"}}}}}}},
            {"opened", "2026-01-01T00:00:00Z"}};
}

}  // namespace

TEST_CASE("a DLBOOK file brings the book, its card and notes") {
    const std::string book = fb2("Книга");
    const std::string packed = make_dlbook(mine("Хорошая книга"), "C:\\книги\\a?.fb2", book, Picture{"png", "x"}, true);
    CHECK(packed.find("secret") == packed.npos);
    {
        Zip zip(packed);
        CHECK(zip.names() == std::vector<Text>{U"dlbook.json", U"card.json", U"book/a_.fb2", U"cover.png"});
        CHECK(zip.read(U"book/a_.fb2") == book);
        CHECK(zip.read(U"card.json").find("secret") == std::string::npos);
        CHECK(zip.read(U"card.json").find("opened") == std::string::npos);
    }
    Shelf shelf;
    const Scanner first = shelf.add("Книга.DLBook", packed);
    CHECK(first.problems.empty());
    CHECK(first.added == 1);
    const Json card = shelf.card();
    CHECK(card["files"][0]["sha256"] == sha256(book));
    CHECK(card["files"][0]["locations"][0]["member"] == "book/a_.fb2");
    CHECK(card["highlights"] == mine("")["highlights"]);
    CHECK(card["note"] == "Хорошая книга");
    CHECK(card["status"] == "reading");
    CHECK(card["rating"] == 4);
    CHECK(card["position"]["percent"] == 33.3);
    CHECK(card["tags"] == Json::array({"дача"}));
    CHECK(card["edits"]["series"] == "Цикл");
    const Location at = locations_of(card).at(0);
    CHECK(read_book(path_of(at.path), at.member).data == book);
    int seen = 0;
    each_book(path_of(at.path), [&](const std::string& member, const BookFile&) { return ++seen, member != at.member; });
    CHECK(seen == 1);

    SECTION("the other one has other notes: nothing of either side is lost") {
        shelf.library.update(card["id"], [](Json& c) {
            c["note"] = "Мои слова";
            c["rating"] = 2;
            c["edits"]["series"] = "Мой цикл";
            c["highlights"][0]["comment"] = "исправлено здесь";
            c["highlights"][0]["changed"] = "2026-02-02T00:00:00Z";
            return true;
        });
        Json other = mine("Хорошая книга");
        other["highlights"].push_back(highlight("b", "ещё один"));
        CHECK(shelf.add("ещё.dlbook", make_dlbook(other, "a.fb2", book, {}, false)).known == 1);
        const Json joined = shelf.card();
        CHECK(joined["note"] == "Мои слова\n\nХорошая книга");
        CHECK(joined["rating"] == 2);
        CHECK(joined["edits"]["series"] == "Мой цикл");
        REQUIRE(joined["highlights"].size() == 2);
        CHECK(joined["highlights"][0]["comment"] == "исправлено здесь");
        CHECK(joined["highlights"][1]["comment"] == "ещё один");
        CHECK(joined["files"][0]["locations"].size() == 2);
    }
    SECTION("the file gets a new version of the book with new notes") {
        Json other = mine("Новая заметка");
        other["highlights"].push_back(highlight("b", "ещё один"));
        Scanner s = shelf.add("Книга.DLBook", make_dlbook(other, "a_.fb2", fb2("Книга, исправленная"), {}, true));
        REQUIRE(s.changed.size() == 1);
        const bool keep = GENERATE(true, false);
        s.resolve(s.changed[0], keep);
        REQUIRE(shelf.library.rows().size() == (keep ? 1 : 2));
        const Json now = *shelf.library.get(s.books.back());
        CHECK(now["note"] == (keep ? "Хорошая книга\n\nНовая заметка" : "Новая заметка"));
        CHECK(now["highlights"].size() == 2);
    }
}

TEST_CASE("the place, the status and the rating are left out if the user wants") {
    Shelf shelf;
    shelf.add("a.dlbook", make_dlbook(mine(""), "a.fb2", fb2("Книга"), {}, false));
    const Json card = shelf.card();
    CHECK(card["status"] == "new");
    CHECK(card["rating"] == 0);
    CHECK(card["position"].is_null());
    CHECK(card["highlights"].size() == 1);
}

TEST_CASE("a book from a DLBOOK file is sorted by the authors of its card") {
    Shelf shelf;
    Json card = mine("");
    card["meta"]["authors"] = {"Leo Tolstoy"};
    card["meta"].erase("sort");
    shelf.add("a.dlbook", make_dlbook(card, "a.fb2", fb2("Книга"), {}, true));
    CHECK(shelf.library.rows().begin()->second.sort == "Tolstoy Leo");
}

TEST_CASE("files that are not a good DLBOOK") {
    const std::string head = R"({"dlbook": 1, "book": "book/a.txt"})", text = "Some text here.";
    const std::vector<std::pair<std::string, std::string>> bad = {
        {zipped({{"x", "1"}}), "damaged file"},
        {zipped({{"dlbook.json", R"({"dlbook": 2, "book": "book/a.txt"})"}, {"book/a.txt", text}}), "newer version"},
        {zipped({{"dlbook.json", R"({"dlbook": "1", "book": "book/a.txt"})"}, {"book/a.txt", text}}), "newer version"},
        {zipped({{"dlbook.json", head}}), "damaged file"},
        {zipped({{"dlbook.json", "[1]"}}), "damaged file"},
        {zipped({{"dlbook.json", R"({"dlbook": 1, "book": ["a"]})"}}), "damaged file"},
        {zipped({{"dlbook.json", head}, {"book/a.txt", text}, {"card.json", "{"}}), "damaged file"},
        {zipped({{"dlbook.json", head}, {"book/a.txt", text}}), "damaged file"},
        {"no archive", "damaged file"},
        {"", "damaged file"}};
    for (const auto& [data, why] : bad) {
        Shelf shelf;
        const Scanner s = shelf.add("a.dlbook", data);
        REQUIRE(s.problems.size() == 1);
        CAPTURE(s.problems[0].reason);
        CHECK(s.problems[0].reason.find(why) != std::string::npos);
        CHECK(shelf.library.rows().empty());
    }
    Shelf shelf;
    const Scanner s = shelf.add("a.dlbook", zipped({{"dlbook.json", head}, {"book/a.txt", text}, {"card.json", R"({
        "meta": {"title": 5, "authors": "x", "year": "1999", "path": "/x"}, "edits": [], "tags": {"a": 1}, "note": 7, "rating": 99,
        "status": "hacked", "position": {"chapter": 0}, "bookmarks": [1, {"id": "x"}, {"id": 1}], "highlights": null,
        "assessment": {"fame": 99, "score": "8/10", "evil": "x"}, "files": [{"sha256": "x"}], "id": "../../x"})"}}));
    CHECK(s.problems.empty());
    const Json card = shelf.card();
    CHECK(card["id"] == sha256(text).substr(0, 32));
    CHECK(card["meta"]["title"] == "a");
    CHECK(card["meta"]["year"] == "1999");
    CHECK_FALSE(card["meta"].contains("path"));
    CHECK(card["files"].size() == 1);
    CHECK(card["rating"] == 0);
    CHECK(card["status"] == "new");
    CHECK(card["note"] == "");
    CHECK(card["bookmarks"].empty());
    CHECK(card["position"].is_null());
    CHECK(card["assessment"] == Json{{"score", 8}});
}

TEST_CASE("the notes of a DLBOOK file survive a stop at every step of a scan") {
    using Fault = FaultyDisk::Fault;
    const Fault fault = GENERATE(Fault::killed, Fault::error_once, Fault::full);
    Temporary books;
    put(books.path / "a.dlbook", make_dlbook(mine("заметка"), "a.fb2", fb2("Книга"), {}, true));
    bool finished = false;
    for (int stop = 1; !finished; ++stop) {
        REQUIRE(stop < 300);
        CAPTURE(stop);
        const Temporary data;
        FaultyDisk disk;
        try {
            Library library(disk, data.path);
            library.set_folder({utf8_of(books.path), true});
            disk.steps = 0;
            disk.stop = stop;
            disk.fault = fault;
            Scanner(library).run();
            finished = disk.steps < stop;
        } catch (const Killed&) {
        } catch (const DiskError&) {
        }
        Disk good;
        Library library(good, data.path);
        library.set_folder({utf8_of(books.path), true});
        Scanner(library).run();
        REQUIRE(library.rows().size() == 1);
        const Json card = *library.get(library.rows().begin()->first);
        CHECK(card["note"] == "заметка");
        CHECK(card["highlights"].size() == 1);
    }
}

TEST_CASE("an assessment from outside is cleaned") {
    const Json got = checked_assessment(*parse_json(R"({"score": "9/10", "fame": 7, "age": "12-15 years", "verdict": " **Good**\u202e\n book ",
        "strengths": "a; b;a", "tags": ["SF, #Space.", "sf"], "genres": null, "knowledge": "GOOD", "difficulty": "x", "number": 2,
        "similar": ["One", {"title": "none"}, {"title": "Two", "author": "Lem", "x": 1}], "date": "2026-01-02", "model": "unknown"})"));
    CHECK(got == *parse_json(R"({"verdict": "Good book", "strengths": ["a", "b"], "tags": ["sf", "space"],
        "knowledge": "good", "score": 9, "age": 12, "similar": [{"title": "One"}, {"title": "Two", "author": "Lem"}], "date": "2026-01-02"})"));
    for (const char* nothing : {"null", "[]", "5", "{}", R"({"date": "2026-01-02"})", R"({"score": true, "fame": 1e300})"}) {
        CHECK(checked_assessment(*parse_json(nothing)).empty());
    }
}

TEST_CASE("the windows of packing a book") {
    Program p;
    p.scan();
    p.run("'альфа' M-b 'p' Esc");
    CHECK(p.showed("Add your place in the book"));
    const Path packed = p.t.path / path_of("Ким Анна - Альфа.dlbook");
    CHECK_FALSE(file_exists(packed));
    p.run("'альфа' M-b 'p' Enter Enter");
    CHECK(p.shows("Saved: "));
    REQUIRE(file_exists(packed));
    p.run("'альфа' M-b 'p' 'n' Enter Esc");
    CHECK(p.showed("already exists"));

    std::filesystem::remove_all(p.data);
    p.run("Esc", nullptr, {utf8_of(packed)});
    const auto cards = p.cards();
    REQUIRE(cards.contains("Альфа"));
    CHECK(cards.at("Альфа")["files"][0]["locations"][0]["member"] == "book/a.fb2");
    // the file of the book cannot be the new file
    p.run("'альфа' M-b 'p' Enter Enter 'y'");
    CHECK(p.showed("the file of the book itself"));

    std::filesystem::remove(packed);
    p.run("'альфа' M-b 'p'");
    CHECK(p.showed("missing or has changed"));
}
