// The opinion of an AI: the request, the answer, and the windows.
#include <catch2/catch_test_macros.hpp>

#include "ai.h"
#include "program.h"
#include "unicode.h"

using namespace dorli;

namespace {

Json good(const std::string& id, const std::string& title = "Альфа") {
    return {{"id", id}, {"title", title}, {"author", "Анна Ким"}, {"knowledge", "good"}, {"score", 9}, {"fame", 4}, {"age", 12},
            {"verdict", "Сильная книга {да}."}, {"strengths", {"язык"}}, {"weaknesses", {"длинно"}}, {"difficulty", "easy"},
            {"tags", {"море", "ночь"}}, {"similar", {{{"title", "Эдем"}, {"author", "Лем"}, {"why", "тоже море"}}}}};
}

// The library with the three books; the code of each by its title.
struct Asking : Program {
    std::map<std::string, std::string> refs;
    Asking() {
        scan();
        for (const auto& [title, card] : cards()) refs[title] = ai_ref(card["id"]);
    }
    Json opinion(const std::string& title) {
        const Json card = cards().at(title);
        return card.contains("assessment") ? card["assessment"] : Json();
    }
};

}  // namespace

TEST_CASE("answers with every kind of trouble") {
    const std::string text = good("x").dump(1);
    REQUIRE(ai_answers(text).books == std::vector{good("x")});
    for (std::size_t n = 0; n < text.size(); ++n) {
        try {
            for (const Json& raw : ai_answers(text.substr(0, n)).books) {
                const Json a = new_assessment(raw);
                opinion_text(a);
                opinion_lines(a, 40);
            }
        } catch (const NoAnswer&) {
        }
    }
    std::string objects, brackets(300000, '['), mixed;
    for (int i = 0; i < 60000; ++i) objects += "{\"a\": ";
    for (int i = 0; i < 60000; ++i) mixed += "{ [ \"x";
    for (const std::string& junk : {std::string(), std::string("{"), objects, brackets, mixed, std::string("[1, 2]"), "[" + std::string(299000, '"') + "]"}) {
        CHECK_THROWS_AS(ai_answers(junk), NoAnswer);
    }
    // Halves of a character, together and alone.
    CHECK(ai_answers(R"({"score": 5, "verdict": "\ud83d\ude00 \ud83d",})").books.at(0)["verdict"] == "😀  ");
    CHECK(ai_answers(R"({"score": 5, "verdict": "\ud83d\ude00 \ud83d"})").books.at(0)["verdict"] == "😀  ");
}

TEST_CASE("an opinion on every width of the window") {
    Json all = new_assessment(good("x"));
    all["weaknesses"].push_back(std::string(300, 'y'));
    for (int width = 4; width < 100; ++width) {
        for (const Line& line : opinion_lines(all, width)) {
            for (const Run& r : line) CHECK(r.x + text_width(r.text) <= std::max(width, 14));
        }
    }
}

TEST_CASE("a request goes to the clipboard and the answer into the card") {
    Asking p;
    p.run("C-p");
    CHECK(p.shows("The request is copied."));
    CHECK(p.desktop.clipboard.find("\"id\": \"" + p.refs["Альфа"] + "\"") != std::string::npos);
    CHECK(p.desktop.clipboard.find(utf8_of(p.books)) == std::string::npos);
    CHECK(looks_like_answer(p.desktop.clipboard));
    p.run("C-v");                               // the request itself comes back
    CHECK(p.shows("This is the request itself."));

    p.desktop.clipboard = "Here it is:\n```json\n" + good(p.refs["Альфа"]).dump(2) + "\n```";
    p.run("C-v");
    CHECK(p.shows("Score: 9 of 10, famous, age 12+, easy to read"));
    CHECK(p.shows("- Эдем - Лем: тоже море"));
    p.run("C-v Esc");
    CHECK(p.opinion("Альфа").is_null());        // nothing is saved without a word of the user
    p.run("C-v Enter Esc");
    CHECK(p.opinion("Альфа").is_null());
    p.run("C-v Enter Down Down Enter Home Enter");
    CHECK(p.shows("Changed cards: 1"));
    CHECK(p.opinion("Альфа")["score"] == 9);
    CHECK(p.cards()["Альфа"]["tags"] == Json{"ночь"});       // the other one was switched off
    p.run("'ai:>=9'");
    CHECK(p.shows("Альфа"));
    CHECK_FALSE(p.shows("Вега"));

    p.desktop.clipboard = R"({"id": ")" + p.refs["Альфа"] + R"(", "score": 3, "fame": 1, "verdict": "Слабо", "tags": ["ночь"]})";
    p.run("C-v Enter");
    CHECK(p.shows("(now: 9/10, famous, 12+)"));
}

TEST_CASE("the opinion of an AI in the card") {
    Asking p;
    p.run("F4 End");
    CHECK(p.shows("Enter - copy a request for an AI chat"));
    p.desktop.clipboard = good(p.refs["Альфа"]).dump();
    p.run("F4 C-v Enter Enter End");
    CHECK(p.shows("9/10"));
    CHECK(p.shows("Strong points"));
    p.run("F4 End Enter");
    CHECK(p.shows("In short"));
    p.run("F4 End Del Enter");               // the first answer is No
    CHECK_FALSE(p.opinion("Альфа").is_null());
    p.run("F4 End Del Right Enter");
    CHECK(p.opinion("Альфа").is_null());
    p.desktop.clipboard = good(p.refs["Вега"], "Вега").dump();
    p.run("F4 C-v Enter Enter");
    CHECK(p.shows("The answer was about another book."));
    CHECK(p.opinion("Вега")["fame"] == 4);
}

TEST_CASE("several books in one request and one answer") {
    Asking p;
    p.run("C-a C-p");
    CHECK(p.shows("Books: 3"));
    p.desktop.clipboard = Json{good(p.refs["Вега"], "Вега"), good(p.refs["Альфа"])}.dump();
    p.run("C-v Enter Enter Enter Enter");
    CHECK(p.showed("1/2: Вега"));
    CHECK(p.shows("Changed cards: 2"));
    CHECK(p.opinion("Вега")["score"] == 9);
    CHECK(p.opinion("Альфа")["score"] == 9);
    CHECK(p.opinion("Бета").is_null());
}

TEST_CASE("an answer without the code of the book") {
    Asking p;
    p.desktop.clipboard = good("lost").dump();
    p.run("C-v Enter Enter");
    CHECK(p.opinion("Альфа")["score"] == 9);
    p.desktop.clipboard = good("lost", "Другая книга").dump();
    p.run("C-v");
    CHECK(p.shows("Is it the same book?"));
    p.run("Down C-v Enter");
    CHECK(p.opinion("Бета").is_null());
    CHECK(p.opinion("Вега").is_null());
    p.run("C-a C-v");
    CHECK(p.shows("Select its line in the list and paste the answer again."));
}

TEST_CASE("an answer that is no good") {
    Asking p;
    p.desktop.clipboard = "";
    p.run("C-v");
    CHECK(p.shows("The clipboard is empty or cannot be read here."));
    p.desktop.clipboard = "Извините, не могу.";
    p.run("C-v");
    CHECK(p.shows("There is no assessment in this text."));
    std::string cut = good(p.refs["Альфа"]).dump();
    cut.resize(cut.find("\"similar\""));
    p.desktop.clipboard = cut;
    p.run("C-v");
    CHECK(p.shows("The end of the answer is missing."));
    // A guess of the AI: its facts are offered, but not marked.
    Json guess = good(p.refs["Альфа"]);
    guess["knowledge"] = "none";
    p.desktop.clipboard = guess.dump();
    p.run("C-v Enter Enter");
    CHECK(p.cards()["Альфа"]["tags"].empty());
    CHECK(p.opinion("Альфа")["knowledge"] == "none");
}

TEST_CASE("the request is saved to a file") {
    Asking p;
    p.run("C-p F2 Enter");
    bool found = false;
    for (const auto& f : std::filesystem::recursive_directory_iterator(p.t.path)) {
        if (f.path().filename() == "request to an AI.txt") found = read_file(f.path()) == p.desktop.clipboard;
    }
    CHECK(found);
}
