// For the tests of everything that comes from outside: reads lines of JSON and answers each with a line of JSON.
//
//     {"do": "get", "url": address, "max": bytes, "seconds": then it is stopped}     from the internet
//     {"do": "search", "query": {...}, "key": of Google Books, "answers": {source: JSON}}
//     {"do": "details", "source": name, "facts": found by the source, "answer": JSON}
//     {"do": "add", "folder": of the dictionaries, "file": path}                     a dictionary
//     {"do": "look_up", "file": of the dictionary, "words": [...], "lang": of the book}
//     {"do": "forms", "words": [...]}                                                dictionary forms in three languages
//     {"do": "plain", "text": article, "kind": letter of StarDict}
//     {"do": "request", "cards": [...], "lang": of the interface}                    a request for an AI
//     {"do": "answers", "text": answer of an AI, "card": of a book}                  what is read in it
#include <chrono>
#include <iostream>
#include <thread>

#include "ai.h"
#include "dictionaries.h"
#include "sources.h"
#include "wordforms.h"

using namespace dorli;

namespace {

// Gives what the test has written, whatever the page is.
struct Answers final : Net {
    Json answers;
    mutable std::mutex mutex;
    mutable Json asked = Json::array();
    std::string get(const std::string& url, const std::atomic<bool>&, std::size_t, const Progress&) const override {
        const std::lock_guard lock(mutex);
        asked.push_back(url);
        for (const auto& [part, answer] : answers.items()) {
            if (url.find(part) != url.npos) return answer.dump();
        }
        throw NotFound();
    }
};

Json shown(const Search& search, const Answers& net) {
    while (!search.done()) std::this_thread::sleep_for(std::chrono::microseconds(50));
    Json found = Json::array(), errors = Json::array();
    for (const Facts& f : search.results()) {
        found.push_back({{"title", f.title}, {"series", f.series}, {"number", f.number}, {"year", f.year}, {"lang", f.lang},
                         {"publisher", f.publisher}, {"isbn", f.isbn}, {"annotation", f.annotation}, {"authors", f.authors},
                         {"tags", f.tags}, {"source", f.source}});
    }
    for (const auto& [name, why] : search.errors()) errors.push_back({name, why});
    return {{"found", found}, {"errors", errors}, {"asked", net.asked}};
}

Json get(const Json& task) {
    std::atomic<bool> stop = false;
    std::thread clock;
    if (task.contains("seconds")) {
        clock = std::thread([&stop, s = task["seconds"].get<double>()] {
            std::this_thread::sleep_for(std::chrono::duration<double>(s));
            stop = true;
        });
    }
    Json out;
    try {
        std::uint64_t all = 0;
        const std::string body = Web(!task.value("http", false)).get(task["url"], stop, task.value("max", Net::max_answer),
                                                                     [&](std::uint64_t, std::uint64_t total) { all = std::max(all, total); });
        out = {{"size", body.size()}, {"start", body.substr(0, 200)}, {"total", all}};
    } catch (const NetError& e) {
        out = {{"error", e.what()}};
    } catch (const Stopped&) {
        out = {{"error", "stopped"}};
    }
    if (clock.joinable()) clock.join();
    return out;
}

Json texts(const std::vector<Text>& words) {
    Json out = Json::array();
    for (const Text& w : words) out.push_back(to_utf8(w));
    return out;
}

Json run(const Json& task) {
    const std::string what = task["do"];
    if (what == "get") return get(task);
    if (what == "add") {
        try {
            Disk disk;
            const Dictionary d = add_dictionary(disk, path_of(task["folder"].get<std::string>()), path_of(task["file"].get<std::string>()));
            return {{"file", utf8_of(d.file)}, {"id", d.id}, {"name", d.name}, {"about", d.about}, {"source", d.source}, {"target", d.target}, {"words", d.words}};
        } catch (const DictError& e) {
            return {{"error", e.what()}};
        }
    }
    if (what == "look_up") {
        const Dictionary d(path_of(task["file"].get<std::string>()));
        Json out = Json::array();
        for (const std::string word : task["words"]) {
            Json found = Json::array();
            for (const Article& a : d.look_up(word, task["lang"].get<std::string>())) found.push_back({a.word, a.text});
            out.push_back({found, d.similar(word)});
        }
        return out;
    }
    if (what == "forms") {
        Json out = Json::array();
        for (const std::string word : task["words"]) {
            const Text key = word_key(from_utf8(word));
            out.push_back({to_utf8(key), texts(irregular_forms(key)), texts(base_forms(key, "en")), texts(base_forms(key, "ru")), texts(base_forms(key, "fr"))});
        }
        return out;
    }
    if (what == "request") return ai_request(task["cards"].get<std::vector<Json>>(), task["lang"].get<std::string>());
    if (what == "answers") {
        Json out = {{"looks", looks_like_answer(task["text"])}};
        try {
            const AiAnswers found = ai_answers(task["text"]);
            const Json card = task["card"];
            Json books = Json::array();
            for (const Json& raw : found.books) {
                Json a = new_assessment(raw);
                Json offers = Json::array();
                for (const auto& [field, value] : ai_offers(card, a)) offers.push_back({field, value});
                const std::string brief = short_opinion(a);
                a.erase("date");
                opinion_text(a);
                for (const int width : {8, 30, 80}) opinion_lines(a, width);
                books.push_back({{"assessment", a}, {"short", brief}, {"offers", offers}, {"name", answer_name(raw)}, {"about", answer_is_about(raw, card)}});
            }
            out["cut"] = found.cut;
            out["books"] = books;
        } catch (const NoAnswer& e) {
            out["error"] = e.what();
        }
        return out;
    }
    if (what == "plain") return plain_article(from_utf8(task["text"].get<std::string>()), from_utf8(task["kind"].get<std::string>()).at(0));
    Answers net;
    if (what == "details") {
        net.answers = {{"http", task["answer"]}};
        Facts facts;
        facts.source = task["source"];
        facts.raw = task["facts"];
        return shown(Search(net, facts), net);
    }
    net.answers = task["answers"];
    std::vector<const Source*> all;
    for (const Source& s : sources()) all.push_back(&s);
    const Json& q = task["query"];
    return shown(Search(net, all, {q["title"], q["author"], q["isbn"], q["year"]}, task["key"]), net);
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    for (std::string line; std::getline(std::cin, line);) {
        std::cout << run(Json::parse(line)).dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
    }
}
