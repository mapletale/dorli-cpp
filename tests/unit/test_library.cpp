#include <catch2/catch_test_macros.hpp>
#include <chrono>

#include "library.h"
#include "temporary.h"

using namespace dorli;

namespace {

BookInfo info(const std::string& title, const std::string& author = "Анна Ким") {
    BookInfo i;
    i.title = title;
    i.authors = {author};
    i.sort = {surname_first(author)};
    i.format = "fb2";
    return i;
}

std::string sha_of(int n) {
    std::string s = std::to_string(n);
    return std::string(64 - s.size(), '0').replace(0, s.size(), s);
}

std::string add(Library& library, int n, const std::string& title) {
    return library.add(info(title), sha_of(n), 1, {"/no/such/" + title + ".fb2", "", 1, 1}).id;
}

std::string titles(const Library& library, const std::string& query = "") {
    std::string out;
    for (const Row* r : library.find(query, Order::title)) out += r->title + ";";
    return out;
}

void put(const Path& file, const std::string& text) {
    Disk disk;
    write_atomic(disk, file, text);
}

}  // namespace

TEST_CASE("what the user writes wins over the file") {
    const Temporary t;
    Disk disk;
    Library library(disk, t.path);
    const std::string id = add(library, 1, "Old");
    library.update(id, [](Json& card) {
        set_card_value(card, "title", "Моё");
        set_card_value(card, "rating", 4);
        return true;
    });
    CHECK(titles(library, "моё rating:4") == "Моё;");
    library.update(id, [](Json& card) {
        set_card_value(card, "title", "Old");
        return true;
    });
    CHECK((*library.get(id))["edits"].empty());
    library.replace_contents(id, sha_of(1), info("New"), sha_of(2), 2, {"/x", "", 2, 2});
    CHECK(titles(library, "rating:4") == "New;");
    CHECK((*library.get(id))["files"][0]["previous"] == Json::array({sha_of(1)}));
    CHECK(library.find_sha(sha_of(1)).empty());
    CHECK(library.find_sha(sha_of(2)) == id);
}

TEST_CASE("the index is made again from the cards") {
    const Temporary t;
    Disk disk;
    {
        Library library(disk, t.path);
        add(library, 1, "A");
        add(library, 2, "B");
    }
    const Path index = t.path / "index.sqlite";
    SECTION("deleted") { std::filesystem::remove(index); }
    SECTION("not a database") { put(index, std::string(5000, 'x')); }
    SECTION("damaged in the middle") {
        std::string data = read_file(index);
        for (std::size_t at = 4096; at < data.size(); at += 97) data[at] = static_cast<char>(data[at] ^ 0x5A);
        put(index, data);
    }
    SECTION("cut short") { put(index, read_file(index).substr(0, 9000)); }
    SECTION("empty") { put(index, ""); }
    Library library(disk, t.path);
    CHECK(titles(library) == "A;B;");
    CHECK(library.find_sha(sha_of(2)) == sha_of(2).substr(0, 32));
}

TEST_CASE("cards that were edited, copied or deleted elsewhere are noticed") {
    const Temporary t;
    Disk disk;
    std::string a, b;
    {
        Library library(disk, t.path);
        a = add(library, 1, "A");
        b = add(library, 2, "B");
    }
    const Path file = t.path / "books" / (a + ".json");
    Json card = *parse_json(read_file(file));
    card["edits"]["title"] = "Edited on another computer";
    put(file, dump_json(card));
    std::filesystem::remove(t.path / "books" / (b + ".json"));
    put(t.path / "books" / "broken.json", "{");
    const Library library(disk, t.path);
    CHECK(titles(library) == "Edited on another computer;");
    CHECK(library.broken() == std::vector<std::string>{"broken.json"});
    CHECK(read_file(t.path / "books" / "broken.json") == "{");
}

TEST_CASE("two removed books with one id do not replace each other") {
    const Temporary t;
    Disk disk;
    Library library(disk, t.path);
    const std::string id = add(library, 1, "First");
    library.replace_contents(id, sha_of(1), info("Second version"), sha_of(2), 1, {"/x", "", 1, 1});
    const std::string other = add(library, 1, "First");      // its first contents are a book of their own again
    CHECK(other == id + "-2");
    library.remove(id);
    CHECK(add(library, 3, "Third") != id);
    library.remove(other);
    CHECK(library.cards().removed_ids().size() == 2);
    CHECK(library.restore(id));
    CHECK_FALSE(library.restore(id));
    CHECK(library.restore(other));
    CHECK(titles(library) == "First;Second version;Third;");
}

TEST_CASE("folders are kept") {
    const Temporary t;
    Disk disk;
    const std::string folder = utf8_of(t.path / "x");
    {
        Library library(disk, t.path);
        library.set_folder({utf8_of(t.path / "y" / ".." / "x" / ""), true});
        library.set_folder({folder, false});
        library.set_folder({utf8_of(t.path / "z"), true});
        library.drop_folder(utf8_of(t.path / "z"));
    }
    const Library library(disk, t.path);
    REQUIRE(library.folders().size() == 1);
    CHECK(library.folders()[0].path == folder);
    CHECK_FALSE(library.folders()[0].texts);
}

// Not run with the others: unit_tests "[speed]"
TEST_CASE("fifty thousand books", "[.][speed]") {
    const Temporary t;
    Disk disk;
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    const auto lap = [&](const char* what) {
        const auto now = Clock::now();
        WARN(what << ": " << std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count() << " ms");
        start = Clock::now();
    };
    {
        Library library(disk, t.path);
        for (int n = 1; n <= 50'000; ++n) {
            library.add(info("Книга номер " + std::to_string(n), "Автор " + std::to_string(n % 3000)), sha_of(n), 1,
                        {"/no/such/" + std::to_string(n), "", 1, 1}, true);
            library.tick();
        }
        library.commit();
        lap("adding");
    }
    lap("closing");
    const Library library(disk, t.path);
    lap("opening");
    CHECK(library.find("").size() == 50'000);
    lap("the whole list by author");
    CHECK(library.find("номер 49", Order::title).size() > 1000);
    lap("a search");
    CHECK(library.find("author:\"=автор 7\" OR tag:none -rating:>3", Order::year).size() == 50'000);
    lap("a search by fields");
    std::vector<const Row*> all = library.find("");
    CHECK(categories(all).size() == 8);
    lap("the list and the categories");
}
