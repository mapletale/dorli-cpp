// For the tests of everything that comes from outside: reads lines of JSON and answers each with a line of JSON.
//
//     {"do": "get", "url": address, "max": bytes, "seconds": then it is stopped}     from the internet
//     {"do": "search", "query": {...}, "key": of Google Books, "answers": {source: JSON}}
//     {"do": "details", "source": name, "facts": found by the source, "answer": JSON}
#include <chrono>
#include <iostream>
#include <thread>

#include "sources.h"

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

Json run(const Json& task) {
    if (task["do"] == "get") return get(task);
    Answers net;
    if (task["do"] == "details") {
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
