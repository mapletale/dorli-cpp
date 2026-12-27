#include <catch2/catch_test_macros.hpp>

#include "fake_net.h"
#include "program.h"
#include "settings.h"
#include "sources.h"

namespace {

const std::string found_ol = R"({"docs": [{"key": "/works/OL1W", "title": "Альфа", "author_name": ["Анна Ким"], "first_publish_year": 1970,
    "language": ["rus"], "publisher": ["Мир"], "isbn": ["111"], "subject": ["Science Fiction", "Роман", "Космос", "nyt:x"]},
    {"key": "/works/OL2W", "title": "О другом", "first_publish_year": 1961}]})";
const std::string work_ol = R"({"description": {"value": "Новая аннотация."}})";

// The program with answers of the sites.
struct Online : Program {
    std::map<std::string, std::string> answers = {{"openlibrary.org/search", found_ol}, {"/works/OL1W", work_ol}, {"fantlab.ru/search", "[]"}};
    std::vector<std::string> asked;
    void go(const std::string& keys) {
        auto net = std::make_unique<FakeNet>();
        net->answers = answers;
        const auto log = net->log;
        site = std::move(net);
        run(keys);
        asked = log->asked;
    }
};

}  // namespace

TEST_CASE("facts from the internet are shown and only the chosen ones are saved") {
    Online p;
    p.scan();
    p.go("C-d Enter Enter Enter");              // the question, the first book, "Save the marked fields"
    CHECK(p.showed("ISBN of the book will be sent"));
    CHECK(p.showed("Альфа - Анна Ким"));
    CHECK(p.showed("Роман; Космос"));
    CHECK(p.shows("Changed cards: 1"));
    Json card = p.cards()["Альфа"];
    CHECK(card["edits"]["publisher"] == "Мир");
    CHECK(card["edits"]["isbn"] == "111");
    CHECK(card["tags"] == Json{"Роман", "Космос"});
    CHECK_FALSE(card["edits"].contains("year"));            // the old value stays, it was not marked
    CHECK_FALSE(card["edits"].contains("annotation"));
    CHECK(Settings::load(p.settings).online);

    // No question the second time. The year is the first line of what is left, then it is saved.
    p.go("C-d Enter Down Enter Up Enter");
    CHECK_FALSE(p.showed("will be sent to"));
    CHECK(p.showed("now: 1961"));
    card = p.cards()["Альфа"];
    CHECK(card["edits"]["year"] == "1970");
    CHECK(card["meta"]["year"] == "1961");
}

TEST_CASE("nothing is sent without a consent") {
    Online p;
    p.scan();
    p.go("C-d Esc");
    CHECK(p.asked.empty());
    CHECK_FALSE(Settings::load(p.settings).online);
}

TEST_CASE("the search can be changed, and a wrong ISBN gives way to the title") {
    Online p;
    put(p.settings, R"({"online": true})");
    p.scan();
    p.answers = {{"q=isbn", R"({"docs": []})"}, {"title=Beta", found_ol}};
    p.go("C-d Enter Tab Tab '123' Enter Esc");
    CHECK(p.showed("nothing was found"));
    CHECK(std::any_of(p.asked.begin(), p.asked.end(), [](const std::string& u) { return u.find("q=isbn%3A123") != u.npos; }));
    CHECK(p.asked.back().find("123") == std::string::npos);
}

TEST_CASE("several books in turn; Esc stops, a book can be left as it is") {
    Online p;
    put(p.settings, R"({"online": true})");
    p.scan();
    p.go("C-a C-d End Enter Enter Enter Esc");
    CHECK(p.showed("Book 1 of 3"));
    CHECK(p.showed("Book 3 of 3"));
    int changed = 0;
    for (const auto& [title, card] : p.cards()) changed += card["edits"].contains("publisher");
    CHECK(changed == 1);
}

TEST_CASE("a site that does not answer can be stopped, and does not hold up the others") {
    Online p;
    put(p.settings, R"({"online": true})");
    p.scan();
    p.answers = {{"openlibrary.org/search", "hang"}, {"fantlab.ru/search", "hang"}};
    p.go("C-d Stop");
    CHECK(p.showed("Asking: Open Library, FantLab"));
    CHECK(p.shows("Альфа"));
    p.answers["fantlab.ru/search"] = R"([{"work_id": 1, "rusname": "Альфа"}])";
    p.go("C-d");
    CHECK(p.shows("Open Library: no answer"));
    p.answers = {{"openlibrary.org/search", "<html>"}};
    p.go("C-d");
    CHECK(p.shows("Open Library: the answer cannot be"));
    CHECK(p.shows("FantLab: nothing"));
}

TEST_CASE("the sources are switched, the key is asked for") {
    Online p;
    p.run("M-l 'e' Enter Down Down Enter 'my key' Enter");
    const Settings s = Settings::load(p.settings);
    CHECK(s.sources_off == std::vector<std::string>{"Open Library"});
    CHECK(s.google_key == "my key");
    CHECK(p.shows("√  Google Books"));
    CHECK_FALSE(p.shows("√  Open Library"));
}

TEST_CASE("facts from the card window") {
    Online p;
    put(p.settings, R"({"online": true})");
    p.scan();
    p.go("F4 C-d Enter Enter");
    CHECK(p.shows("Мир"));
    CHECK(p.shows("Look online"));
}

TEST_CASE("a value of a strange type in an answer does not stop the search") {
    FakeNet net;
    net.answers = {{"openlibrary", R"({"docs": [5, null, {"title": ["x"]}, {"title": 7, "author_name": "Лем", "subject": {"a": 1}, "isbn": [null]}]})"},
                   {"fantlab", R"({"matches": "x"})"}, {"googleapis", R"([{"items": 1}])"}};
    std::vector<const Source*> all;
    for (const Source& s : sources()) all.push_back(&s);
    const Search search(net, all, {"7", "", "", ""}, "k");
    while (!search.done()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(search.errors().empty());
    REQUIRE(search.results().size() == 1);
    CHECK(search.results()[0].title == "7");
    CHECK(search.results()[0].authors == std::vector<std::string>{"Лем"});
}

TEST_CASE("only https") {
    const std::atomic<bool> stop = false;
    CHECK_THROWS_AS(Web().get("http://localhost/", stop), NetError);
    CHECK_THROWS_AS(Web().get("file:///etc/passwd", stop), NetError);
    CHECK(with_parameters("https://a/b", {{"q", "мир & x"}, {"n", "1"}}) == "https://a/b?q=%D0%BC%D0%B8%D1%80+%26+x&n=1");
}
