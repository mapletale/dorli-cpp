// Facts about books from the internet: Open Library, FantLab and Google Books. Nothing is sent until the user asks.
#pragma once

#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "net.h"

namespace dorli {

struct BookQuery {
    std::string title, author, isbn, year;
};

// What a source knows about one book.
struct Facts {
    std::string title, series, number, year, lang, publisher, isbn, annotation;
    std::vector<std::string> authors, tags;
    std::string source;
    Json raw;                           // as the source gave it, for details()
};

struct Source {
    using Ask = std::function<Json(const std::string& url, const Net::Parameters&)>;
    std::string name;
    bool needs_key = false;             // from the user
    std::function<std::vector<Json>(const BookQuery&, const std::string& key, const Ask&)> search;
    std::function<Json(Json facts, const Ask&)> details;        // more about the chosen book; empty if there is no more
};
const std::vector<Source>& sources();

// Clean facts of the right types, whatever the source has sent; nothing if there is no title.
std::optional<Facts> tidy_facts(const Json& raw, const std::string& source);

// The sources are asked at the same time, and the program stays alive.
class Search {
public:
    using Error = std::pair<std::string, std::string>;          // the name of the source, the reason

    // key: of Google Books.
    Search(const Net& net, std::vector<const Source*> asked, BookQuery query, const std::string& key);
    // Asks the source of the facts for more.
    Search(const Net& net, const Facts& facts);

    std::vector<std::string> left() const;          // no answer yet
    bool done() const { return left().empty(); }
    std::vector<Error> errors() const;
    // The books most like the one that was asked for first, then the best of every source.
    std::vector<Facts> results() const;

private:
    struct Part {
        std::string name;
        std::vector<Facts> found;
        std::string error;
        bool done = false;
    };
    void start(const Net& net, const Source& source, std::function<std::vector<Json>(const Source::Ask&)> work);
    int distance(const Facts& facts) const;

    std::optional<BookQuery> query_;
    mutable std::mutex mutex_;
    std::deque<Part> parts_;
    std::deque<Task> tasks_;                        // the last ones: they use the others
};

}  // namespace dorli
