#include <catch2/catch_test_macros.hpp>
#include <algorithm>

#include "search.h"
#include "sha256.h"

using namespace dorli;

namespace {

Row row(const char* id, const char* title, const char* authors = "", const char* tags = "", const char* genres = "",
        const char* series = "", const char* year = "", int rating = 0, const char* status = "new", const char* lang = "",
        double percent = 0) {
    Row r;
    r.id = id;
    r.title = title;
    r.authors = r.sort = authors;
    r.tags = tags;
    r.genres = genres;
    r.series = series;
    r.year = year;
    r.rating = rating;
    r.status = status;
    r.lang = lang;
    r.percent = percent;
    r.search = fold(r.title + "\n" + r.authors + "\n" + r.series + "\n" + r.tags + "\n" + r.genres);
    set_keys(r);
    return r;
}

const std::vector<Row> books = {
    row("war", "War and Peace", "Leo Tolstoy", "classic\nto read", "War prose", "", "1869", 5, "new", "en"),
    row("sol", "Солярис", "Станислав Лем", "sf", "", "", "1961", 4, "finished", "ru"),
    row("omen", "Good Omens", "Terry Pratchett, Neil Gaiman", "fantasy\nhumor", "", "", "1990", 0, "new", "", 40),
    row("dune", "Dune: Messiah", "Frank Herbert", "sf\nclassic", "", "Dune"),
    row("elka", "Ёлка", "Михаил Зощенко"),
};

std::string found(const std::string& query) {
    const RowTest test = compile_query(query);
    std::string out;
    for (const Row& r : books) {
        if (!test || test(r)) out += (out.empty() ? "" : " ") + r.id;
    }
    return out;
}

}  // namespace

TEST_CASE("the search language") {
    const std::string all = "war sol omen dune elka";
    const std::pair<const char*, std::string> cases[] = {
        {"", all}, {"war", "war"}, {"peace tolstoy", "war"}, {"\"and peace\"", "war"}, {"елка", "elka"}, {"ЁЛКА", "elka"},
        {"dune: mess", "dune"}, {"tag:sf", "sol dune"}, {"tag:cla", "war dune"}, {"tag:\"=war prose\"", "war"}, {"tag:=cla", ""},
        {"tag:sf tag:classic", "dune"}, {"tag:sf OR tag:fantasy", "sol omen dune"},
        {"(tag:sf OR tag:fantasy) -status:finished", "omen dune"}, {"NOT tag:sf", "war omen elka"}, {"NOT NOT tag:sf", "sol dune"},
        {"tag:none", "elka"}, {"-tag:any", "elka"}, {"series:any", "dune"}, {"rating:>=4", "war sol"}, {"rating:5", "war"},
        {"rating:none", "omen dune elka"}, {"year:1900..1970", "sol"}, {"year:<1900", "war"}, {"year:1961..", "sol omen"},
        {"read:>0", "omen"}, {"author:\"=Neil Gaiman\"", "omen"}, {"author:лем", "sol"}, {"lang:ru", "sol"},
        // what is not finished does not limit the list
        {"tag:", all}, {"(", all}, {")", all}, {"(tag:sf", "sol dune"}, {"tag:sf OR", "sol dune"}, {"tag:\"sf", "sol dune"},
        {"rating:>", all}, {"NOT", all}, {"- war", ""}, {"tag:sf)", "sol dune"}, {"\"", all}};
    for (const auto& [query, books_found] : cases) {
        INFO(query);
        CHECK(found(query) == books_found);
    }
}

TEST_CASE("a pasted text is not too much for the search") {
    CHECK_NOTHROW(found(std::string(200'000, '(')));
    std::string text;
    for (int i = 0; i < 20'000; ++i) text += "NOT ( - ";
    CHECK_NOTHROW(found(text));
    CHECK_NOTHROW(found("\xff\xfe\xd0 tag:\xd0"));
}

TEST_CASE("values with commas and quotation marks are found exactly") {
    const Row a = row("a", "A", "Martin Luther King, Jr., Philip \"Phil\" Dick"), b = row("b", "B", "King, Stephen");
    const auto finds = [](const Row& r, const char* name) { return compile_query(exact_query("author", name))(r); };
    CHECK(finds(a, "Martin Luther King, Jr."));
    CHECK(finds(a, "Philip \"Phil\" Dick"));
    CHECK_FALSE(finds(a, "King, Stephen"));
    CHECK(finds(b, "King"));
}

TEST_CASE("categories find the books they count") {
    std::vector<const Row*> all;
    for (const Row& r : books) all.push_back(&r);
    int values = 0;
    for (const auto& category : categories(all)) {
        for (const auto& v : category.values) {
            INFO(v.query);
            const RowTest test = compile_query(v.query);
            CHECK(std::count_if(books.begin(), books.end(), test) == v.books);
            ++values;
        }
    }
    CHECK(values > 15);
}

TEST_CASE("the list is sorted as a catalogue") {
    const std::vector<Row> some = {row("1", "Ёлка", "Яшин"), row("2", "The Берег", "Абрамов", "", "", "", "", 3), row("3", "елка в лесу", "Мей"),
                                   row("4", "", "Мей", "", "", "", "", 5)};
    const auto sorted = [&](Order order, bool reverse = false) {
        std::vector<const Row*> rows;
        for (const Row& r : some) rows.push_back(&r);
        sort_rows(rows, order, reverse);
        std::string out;
        for (const Row* r : rows) out += r->id;
        return out;
    };
    CHECK(sorted(Order::author) == "2431");
    CHECK(sorted(Order::title) == "2134");
    CHECK(sorted(Order::title, true) == "3124");        // no title: always last
    CHECK(sorted(Order::rating) == "4231");
    CHECK(sorted(Order::rating, true) == "2431");
}

TEST_CASE("SHA-256") {
    CHECK(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256(std::string(1'000'000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
