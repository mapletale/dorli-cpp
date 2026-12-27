#include "sources.h"

#include <algorithm>
#include <set>

#include "bookinfo.h"
#include "regex.h"
#include "search.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::size_t most_tags = 6, most_books = 10;

// The member of an object, or null. The sites leave out what they do not know.
const Json& at(const Json& value, const char* key) {
    static const Json none;
    if (!value.is_object()) return none;
    const auto i = value.find(key);
    return i == value.end() ? none : *i;
}
const Json& list_at(const Json& value, const char* key) {
    static const Json none = Json::array();
    const Json& v = at(value, key);
    return v.is_array() ? v : none;
}
bool is_nothing(const Json& v) {
    return v.is_null() || (v.is_string() && v.get_ref<const std::string&>().empty()) || (v.is_structured() && v.empty()) ||
           (v.is_boolean() && !v.get<bool>()) || (v.is_number() && v.get<double>() == 0);
}
const Json& first_of(const Json& a, const Json& b) { return is_nothing(a) ? b : a; }

std::string text_of(const Json& v) {
    if (is_nothing(v) || v.is_structured()) return "";
    return v.is_string() ? v.get<std::string>() : v.dump();
}

// Text without HTML and the [tags] of forums.
std::string plain(const Json& v) {
    static const Regex breaks(R"(<(br|/p|/div|/li)\b[^>]*>)", "i"), tags(R"(<[^>]+>|\[/?[a-z]+(?:=[^\]]*)?\])");
    const Text text = unescape_html(tags.replace(breaks.replace(from_utf8(text_of(v)), U"\n"), U""));
    std::vector<Text> lines;
    for (const Text& line : split_lines(text)) {
        if (Text l = join(split_words(line), U" "); !l.empty()) lines.push_back(std::move(l));
    }
    return to_utf8(join(lines, U"\n"));
}

std::string one_line(const Json& v) { return to_utf8(join(split_words(from_utf8(plain(v))), U" ")); }

std::string digits_of(const std::string& isbn) {
    std::string out;
    std::copy_if(isbn.begin(), isbn.end(), std::back_inserter(out), [](char c) { return (c >= '0' && c <= '9') || c == 'X' || c == 'x'; });
    return out;
}

std::string without_quotes(std::string text) {
    std::erase(text, '"');
    return text;
}

// ---------------------------------------------------------------- Open Library
std::vector<Json> search_open_library(const BookQuery& q, const std::string&, const Source::Ask& ask) {
    Net::Parameters p;
    if (!q.isbn.empty()) {
        p = {{"q", "isbn:" + digits_of(q.isbn)}};
    } else {
        p = {{"title", q.title}};
        if (!q.author.empty()) p.emplace_back("author", q.author);
    }
    p.insert(p.end(), {{"fields", "key,title,author_name,first_publish_year,language,subject,publisher,isbn"}, {"limit", "10"}});
    const Json found = ask("https://openlibrary.org/search.json", p);
    std::vector<Json> out;
    for (const Json& d : list_at(found, "docs")) {
        // A work has many editions; only what is the same in all of them is a fact about it.
        const auto only = [&](const char* key) { return list_at(d, key).size() == 1 ? list_at(d, key)[0] : Json(""); };
        Json tags = Json::array();
        for (const Json& s : list_at(d, "subject")) {           // "nyt:..." and "Accessible book" are marks of the site
            const std::string tag = text_of(s), low = to_utf8(lower(from_utf8(tag)));
            if (tag.find_first_of(":=") == tag.npos && !low.starts_with("open library") && low != "accessible book" &&
                low != "protected daisy" && low != "in library" && low != "fiction") {
                tags.push_back(tag);
            }
        }
        const Json isbn = only("isbn");
        out.push_back({{"title", at(d, "title")}, {"authors", at(d, "author_name")}, {"year", at(d, "first_publish_year")},
                       {"lang", only("language")}, {"publisher", only("publisher")}, {"isbn", is_nothing(isbn) ? Json(q.isbn) : isbn},
                       {"tags", tags}, {"key", at(d, "key")}});
    }
    return out;
}

Json details_open_library(Json facts, const Source::Ask& ask) {
    const std::string key = text_of(at(facts, "key"));
    if (!key.starts_with("/works/")) return facts;
    const Json work = ask("https://openlibrary.org" + key + ".json", {});
    const Json& about = at(work, "description");
    // What follows the line is a list of sources and links.
    static const Regex line(R"(\n-{5,})");
    const Text text = from_utf8(plain(about.is_object() ? at(about, "value") : about));
    const auto end = line.search(text);
    facts["annotation"] = to_utf8(end ? TextView(text).substr(0, end->start()) : TextView(text));
    return facts;
}

// ---------------------------------------------------------------- FantLab
Json names(const Json& v) {
    Json out = Json::array();
    const std::string text = plain(v);
    for (std::size_t i = 0; i <= text.size();) {
        const std::size_t end = std::min(text.find(',', i), text.size());
        const Text name(strip(from_utf8(text.substr(i, end - i))));
        if (!name.empty()) out.push_back(to_utf8(name));
        i = end + 1;
    }
    return out;
}

std::vector<Json> search_fantlab(const BookQuery& q, const std::string&, const Source::Ask& ask) {
    const std::string words = q.title + (q.title.empty() || q.author.empty() ? "" : " ") + q.author;
    if (words.empty()) return {};
    const Json got = ask("https://api.fantlab.ru/search-works", {{"q", words}, {"page", "1"}, {"onlymatches", "1"}});
    std::vector<Json> out;
    for (const Json& d : got.is_array() ? got : list_at(got, "matches")) {
        if (out.size() == most_books) break;
        out.push_back({{"title", first_of(at(d, "rusname"), at(d, "name"))},
                       {"authors", names(first_of(at(d, "all_autor_rusname"), at(d, "all_autor_name")))},
                       {"year", at(d, "year")}, {"key", at(d, "work_id")}});
    }
    return out;
}

Json details_fantlab(Json facts, const Source::Ask& ask) {
    const std::string key = digits_of(text_of(at(facts, "key")));
    if (key.empty()) return facts;
    const Json d = ask("https://api.fantlab.ru/work/" + key + "/extended", {});
    facts["annotation"] = plain(at(d, "work_description"));
    Json people = Json::array();
    for (const Json& a : list_at(d, "authors")) {
        if (!is_nothing(at(a, "name"))) people.push_back(at(a, "name"));
    }
    if (!people.empty()) facts["authors"] = people;
    facts["tags"] = Json::array();
    for (const Json& group : list_at(at(d, "classificatory"), "genre_group")) {
        // The other groups describe the plot, the place and the age of the reader.
        if (!text_of(at(group, "label")).starts_with("Жанр")) continue;
        for (const Json& g : list_at(group, "genre")) facts["tags"].push_back(at(g, "label"));
    }
    for (const Json& s : list_at(d, "work_root_saga")) {
        if (text_of(at(s, "work_type")) != "Цикл") continue;
        facts["series"] = at(s, "work_name");
        break;
    }
    return facts;
}

// ---------------------------------------------------------------- Google Books
std::vector<Json> search_google(const BookQuery& q, const std::string& key, const Source::Ask& ask) {
    std::string words = "isbn:" + digits_of(q.isbn);
    if (q.isbn.empty()) {
        words = "intitle:\"" + without_quotes(q.title) + "\"";
        if (!q.author.empty()) words += " inauthor:\"" + without_quotes(q.author) + "\"";
    }
    Net::Parameters p = {{"q", words}, {"maxResults", "10"}, {"printType", "books"}};
    if (!key.empty()) p.emplace_back("key", key);
    std::vector<Json> out;
    const Json found = ask("https://www.googleapis.com/books/v1/volumes", p);
    for (const Json& item : list_at(found, "items")) {
        const Json& v = at(item, "volumeInfo");
        std::string isbn[2];
        for (const Json& i : list_at(v, "industryIdentifiers")) {
            const std::string type = text_of(at(i, "type"));
            if (type == "ISBN_13" || type == "ISBN_10") isbn[type == "ISBN_10"] = text_of(at(i, "identifier"));
        }
        const std::string title = text_of(at(v, "title")), more = text_of(at(v, "subtitle"));
        Json tags = Json::array();
        for (const Json& c : list_at(v, "categories")) {
            const std::string all = text_of(c);
            for (std::size_t i = 0; i <= all.size();) {
                const std::size_t end = std::min(all.find('/', i), all.size());
                tags.push_back(all.substr(i, end - i));
                i = end + 1;
            }
        }
        out.push_back({{"title", title + (title.empty() || more.empty() ? "" : ". ") + more}, {"authors", at(v, "authors")},
                       {"year", at(v, "publishedDate")}, {"lang", at(v, "language")}, {"publisher", at(v, "publisher")},
                       {"isbn", isbn[isbn[0].empty()]}, {"tags", tags}, {"annotation", at(v, "description")}});
    }
    return out;
}

std::set<Text> words_of(const std::string& text) {
    std::set<Text> out;
    for (Text& w : word_runs(from_utf8(fold(text)))) {
        if (w.size() > 1) out.insert(std::move(w));
    }
    return out;
}

}  // namespace

const std::vector<Source>& sources() {
    static const std::vector<Source> all = {{"Open Library", false, search_open_library, details_open_library},
                                            {"FantLab", false, search_fantlab, details_fantlab},
                                            {"Google Books", true, search_google, {}}};
    return all;
}

std::optional<Facts> tidy_facts(const Json& raw, const std::string& source) {
    static const Regex year("(?<![" DORLI_RE_D "])[" DORLI_RE_D "]{4}(?![" DORLI_RE_D "])");
    Facts out;
    out.title = one_line(at(raw, "title"));
    if (out.title.empty()) return std::nullopt;
    out.raw = raw;
    out.source = source;
    out.series = one_line(at(raw, "series"));
    out.number = one_line(at(raw, "number"));
    out.publisher = one_line(at(raw, "publisher"));
    out.isbn = one_line(at(raw, "isbn"));
    out.lang = language(one_line(at(raw, "lang")));
    out.annotation = plain(at(raw, "annotation"));
    const Text date = from_utf8(one_line(at(raw, "year")));
    if (const auto m = year.search(date)) out.year = to_utf8((*m)[0]);
    const auto list = [&](const char* key) {
        std::vector<std::string> values;
        const Json& v = at(raw, key);
        for (const Json& x : v.is_array() ? v : Json::array({v})) {
            std::string text = one_line(x);
            if (!text.empty() && std::find(values.begin(), values.end(), text) == values.end()) values.push_back(std::move(text));
        }
        return values;
    };
    out.authors = list("authors");
    out.tags = list("tags");
    if (out.tags.size() > most_tags) out.tags.resize(most_tags);
    return out;
}

Search::Search(const Net& net, std::vector<const Source*> asked, BookQuery query, const std::string& key) : query_(std::move(query)) {
    for (const Source* s : asked) start(net, *s, [s, key, q = *query_](const Source::Ask& ask) { return s->search(q, key, ask); });
}

Search::Search(const Net& net, const Facts& facts) {
    for (const Source& s : sources()) {
        if (s.name != facts.source || !s.details) continue;
        start(net, s, [&s, raw = facts.raw](const Source::Ask& ask) { return std::vector<Json>{s.details(raw, ask)}; });
    }
}

void Search::start(const Net& net, const Source& source, std::function<std::vector<Json>(const Source::Ask&)> work) {
    Part* part;
    {
        const std::lock_guard lock(mutex_);
        part = &parts_.emplace_back();
        part->name = source.name;
    }
    tasks_.emplace_back([this, &net, part, name = source.name, work = std::move(work)](const std::atomic<bool>& stop) {
        std::vector<Facts> found;
        std::string error;
        try {
            const auto ask = [&](const std::string& url, const Net::Parameters& p) { return net.json(url, p, stop); };
            for (const Json& raw : work(ask)) {
                if (auto f = tidy_facts(raw, name)) found.push_back(std::move(*f));
            }
        } catch (const Stopped&) {
        } catch (const Json::exception&) {
            error = to_translate("the answer cannot be understood");
        } catch (const std::exception& e) {
            error = e.what();
        }
        const std::lock_guard lock(mutex_);
        part->found = std::move(found);
        part->error = std::move(error);
        part->done = true;
    });
}

std::vector<std::string> Search::left() const {
    const std::lock_guard lock(mutex_);
    std::vector<std::string> out;
    for (const Part& p : parts_) {
        if (!p.done) out.push_back(p.name);
    }
    return out;
}

std::vector<Search::Error> Search::errors() const {
    const std::lock_guard lock(mutex_);
    std::vector<Error> out;
    for (const Part& p : parts_) {
        if (!p.error.empty()) out.emplace_back(p.name, p.error);
    }
    return out;
}

int Search::distance(const Facts& facts) const {
    const auto title = words_of(query_->title), author = words_of(query_->author), other = words_of(facts.title);
    const auto has_all = [](const std::set<Text>& all, const std::set<Text>& some) {
        return std::includes(all.begin(), all.end(), some.begin(), some.end());
    };
    const bool same_author = author.empty() || std::any_of(facts.authors.begin(), facts.authors.end(), [&](const std::string& a) {
        const auto words = words_of(a);
        return std::any_of(author.begin(), author.end(), [&](const Text& w) { return words.contains(w); });
    });
    const int far = (title != other) + !has_all(other, title) + 2 * !same_author;
    return 2 * far + (facts.year != query_->year);
}

std::vector<Facts> Search::results() const {
    std::vector<Facts> out;
    {
        const std::lock_guard lock(mutex_);
        for (std::size_t i = 0;; ++i) {
            const std::size_t before = out.size();
            for (const Part& p : parts_) {
                if (i < p.found.size()) out.push_back(p.found[i]);
            }
            if (out.size() == before) break;
        }
    }
    if (query_) {
        std::vector<std::pair<int, std::size_t>> order;
        for (std::size_t i = 0; i < out.size(); ++i) order.emplace_back(distance(out[i]), i);
        std::sort(order.begin(), order.end());
        std::vector<Facts> sorted;
        for (const auto& [far, i] : order) sorted.push_back(std::move(out[i]));
        return sorted;
    }
    return out;
}

}  // namespace dorli
