#include "search.h"

#include <algorithm>
#include <array>
#include <unordered_map>

#include "regex.h"
#include "text.h"

namespace dorli {

namespace {

constexpr std::array<std::string_view, 4> statuses = {"new", "reading", "finished", "paused"};

// ---------------------------------------------------------------- numbers
struct Number {
    std::size_t end;
    double value;
};

// The first number at or after a place of the text: "c. 1961" -> 1961. Digits of any script.
std::optional<Number> number_in(TextView text, std::size_t from = 0) {
    std::size_t i = from;
    while (i < text.size() && !is_digit(text[i])) ++i;
    if (i == text.size()) return std::nullopt;
    double n = 0, part = 1;
    for (; i < text.size() && is_digit(text[i]); ++i) n = n * 10 + digit_value(text[i]);
    if (i + 1 < text.size() && text[i] == U'.' && is_digit(text[i + 1])) {
        double digits = 0;
        for (++i; i < text.size() && is_digit(text[i]); ++i) {
            digits = digits * 10 + digit_value(text[i]);
            part *= 10;
        }
        n += digits / part;
    }
    return Number{i, n};
}

std::optional<double> number_of(std::string_view text) {
    const auto n = number_in(from_utf8(text));
    return n ? std::optional(n->value) : std::nullopt;
}

// ---------------------------------------------------------------- fields
enum class Type { text, tags, authors, number, flag };

struct Field {
    std::string_view name;
    Type type;
    const std::string Row::* text = nullptr;
    std::optional<double> (*number)(const Row&) = nullptr;     // nothing: the book has no such number
    bool Row::* flag = nullptr;
};

std::optional<double> filled(double n) { return n != 0 ? std::optional(n) : std::nullopt; }

const std::array<Field, 28> known_fields = {{
    {"title", Type::text, &Row::title},
    {"author", Type::authors, &Row::authors},
    {"authors", Type::authors, &Row::authors},
    {"series", Type::text, &Row::series},
    {"tag", Type::tags, &Row::tags},
    {"tags", Type::tags, &Row::tags},
    {"genre", Type::text, &Row::genres},
    {"lang", Type::text, &Row::lang},
    {"language", Type::text, &Row::lang},
    {"publisher", Type::text, &Row::publisher},
    {"isbn", Type::text, &Row::isbn},
    {"format", Type::text, &Row::format},
    {"status", Type::text, &Row::status},
    {"rating", Type::number, nullptr, [](const Row& r) { return filled(r.rating); }},
    {"year", Type::number, &Row::year, [](const Row& r) { return filled(number_of(r.year).value_or(0)); }},
    {"read", Type::number, nullptr, [](const Row& r) { return std::optional(r.percent); }},
    {"number", Type::number, &Row::number, [](const Row& r) { return filled(number_of(r.number).value_or(0)); }},
    {"note", Type::text, &Row::note},
    {"file", Type::text, &Row::files},
    {"added", Type::text, &Row::added},
    {"opened", Type::text, &Row::opened},
    {"notes", Type::number, nullptr, [](const Row& r) { return filled(r.notes); }},
    {"comment", Type::text, &Row::comments},
    {"missing", Type::flag, nullptr, nullptr, &Row::missing},
    {"drm", Type::flag, nullptr, nullptr, &Row::drm},
    {"ai", Type::number, nullptr, [](const Row& r) { return filled(r.ai); }},
    {"fame", Type::number, nullptr, [](const Row& r) { return filled(r.fame); }},
    {"age", Type::number, &Row::age, [](const Row& r) { return number_of(r.age); }},
}};

const Field* field_named(TextView name) {
    const std::string low = to_utf8(lower(name));
    for (const Field& field : known_fields) {
        if (field.name == low) return &field;
    }
    return nullptr;
}

// ---------------------------------------------------------------- tests
bool contains(std::string_view text, std::string_view word) { return text.find(word) != text.npos; }

bool has_line(std::string_view text, std::string_view line) {
    while (true) {
        const std::size_t end = text.find('\n');
        if (text.substr(0, end) == line) return true;
        if (end == text.npos) return false;
        text.remove_prefix(end + 1);
    }
}

bool is_filled(const Row& row, const Field& field) {
    if (field.type == Type::tags) return !row.tags.empty() || !row.genres.empty();
    if (field.text) return !(row.*field.text).empty();
    return field.number(row).value_or(0) != 0;
}

RowTest number_test(const Field& field, TextView value) {
    enum { equal, more, less, at_least, at_most, between } op = equal;
    std::size_t at = 0;
    if (value.starts_with(U">=")) {
        op = at_least, at = 2;
    } else if (value.starts_with(U"<=")) {
        op = at_most, at = 2;
    } else if (value.starts_with(U">")) {
        op = more, at = 1;
    } else if (value.starts_with(U"<")) {
        op = less, at = 1;
    } else if (value.starts_with(U"=")) {
        at = 1;
    }
    value.remove_prefix(at);
    std::optional<double> last;
    if (const std::size_t dots = value.find(U".."); dots != value.npos) {
        op = between;
        if (const auto n = number_in(value.substr(dots + 2))) last = n->value;
        value = value.substr(0, dots);
    }
    const auto first = number_in(value);
    if (!first) return {};
    return [get = field.number, op, a = first->value, last](const Row& row) {
        const auto n = get(row);
        if (!n) return false;
        switch (op) {
            case equal: return *n == a;
            case more: return *n > a;
            case less: return *n < a;
            case at_least: return *n >= a;
            case at_most: return *n <= a;
            case between: return a <= *n && (!last || *n <= *last);
        }
        return false;
    };
}

// A test for one word; empty if it does not limit anything yet.
RowTest word_test(const Field* field, TextView value) {
    const std::string whole = fold(to_utf8(value));
    const Text wide = from_utf8(whole);
    const TextView low = strip(wide);
    if (!field) {
        if (low.empty()) return {};
        return [whole](const Row& row) { return contains(row.search, whole); };
    }
    if (low.empty() || low == U"=") return {};
    if (field->type == Type::flag) {
        const bool yes = low == U"yes" || low == U"true" || low == U"1" || low == U"any";
        return [flag = field->flag, yes](const Row& row) { return row.*flag == yes; };
    }
    if (low == U"none" || low == U"any" || low == U"false" || low == U"true") {
        const bool want = low == U"any" || low == U"true";
        return [field, want](const Row& row) { return is_filled(row, *field) == want; };
    }
    if (field->type == Type::number) return number_test(*field, low);
    const bool exact = low.starts_with(U"=");
    const std::string word = to_utf8(exact ? low.substr(1) : low);
    return [field, exact, word](const Row& row) {
        std::string text = row.*field->text;
        if (field->type == Type::tags) text += "\n" + row.genres;
        text = fold(text);
        std::erase(text, '"');                  // a phrase in a query cannot hold quotation marks
        if (!exact) return contains(text, word);
        // a name can have a comma too: "King, Jr."
        if (field->type == Type::authors) return contains(", " + text + ", ", ", " + word + ", ");
        return has_line(text, word);
    };
}

RowTest all_of(std::vector<RowTest> tests) {
    std::erase_if(tests, [](const RowTest& t) { return !t; });
    if (tests.empty()) return {};
    if (tests.size() == 1) return std::move(tests[0]);
    return [tests = std::move(tests)](const Row& row) {
        return std::all_of(tests.begin(), tests.end(), [&](const RowTest& t) { return t(row); });
    };
}

RowTest any_of(std::vector<RowTest> tests) {
    std::erase_if(tests, [](const RowTest& t) { return !t; });
    if (tests.empty()) return {};
    if (tests.size() == 1) return std::move(tests[0]);
    return [tests = std::move(tests)](const Row& row) {
        return std::any_of(tests.begin(), tests.end(), [&](const RowTest& t) { return t(row); });
    };
}

// ---------------------------------------------------------------- grammar
struct Token {
    enum Kind { open, close, either, negative, test } kind;
    RowTest value;
};

std::vector<Token> tokens_of(TextView text) {
    static const Regex token("[" DORLI_RE_S R"x(]*(?:([()])|(-)?(?:([)x" DORLI_RE_W R"x(]+):)?(?:"([^"]*)"?|([^()")x" DORLI_RE_S
                             R"x(]+|(?<=:)(?=[())x" DORLI_RE_S "]|$))))");
    std::vector<Token> out;
    for (std::size_t at = 0; at < text.size();) {
        const auto m = token.match(text.substr(at));
        if (!m || m->end() == 0) {
            ++at;
            continue;
        }
        at += m->end();
        if (m->has(1)) {
            out.push_back({(*m)[1] == U"(" ? Token::open : Token::close, {}});
            continue;
        }
        bool minus = m->has(2);
        const bool phrase = m->has(4);
        Text value(phrase ? (*m)[4] : (*m)[5]);
        if (!phrase && !minus && !m->has(3) && (value == U"OR" || value == U"NOT" || value == U"AND")) {
            if (value != U"AND") out.push_back({value == U"OR" ? Token::either : Token::negative, {}});
            continue;
        }
        const Field* field = m->has(3) ? field_named((*m)[3]) : nullptr;
        if (m->has(3) && !field) value = Text((*m)[3]) + U":" + value;      // "Dune:" is part of a title
        if (minus && (value.empty() || value == U"-")) {                    // a lone dash
            minus = false;
            if (!value.empty()) value = U"--";
        }
        if (minus) out.push_back({Token::negative, {}});
        out.push_back({Token::test, word_test(field, value)});
    }
    return out;
}

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

    RowTest whole() {
        std::vector<RowTest> tests;
        while (at_ < tokens_.size()) {
            tests.push_back(either());
            ++at_;                              // a bracket that was never opened
        }
        return all_of(std::move(tests));
    }

private:
    static constexpr int deepest = 200;         // brackets in brackets; a pasted text may have any number of them

    bool is(Token::Kind kind) const { return at_ < tokens_.size() && tokens_[at_].kind == kind; }
    bool more() const { return at_ < tokens_.size() && !is(Token::close) && !is(Token::either); }

    RowTest either() {
        std::vector<RowTest> parts;
        parts.push_back(every());
        while (is(Token::either)) {
            ++at_;
            parts.push_back(every());
        }
        return any_of(std::move(parts));
    }

    RowTest every() {
        std::vector<RowTest> tests;
        while (more()) tests.push_back(one());
        return all_of(std::move(tests));
    }

    RowTest one() {
        bool negative = false;
        while (is(Token::negative)) {
            negative = !negative;
            ++at_;
        }
        if (!more()) return {};
        RowTest test;
        if (is(Token::open)) {
            ++at_;
            if (depth_ < deepest) {
                ++depth_;
                test = either();
                --depth_;
                ++at_;                          // the closing bracket
            }
        } else {
            test = std::move(tokens_[at_++].value);
        }
        if (!negative || !test) return test;
        return [test = std::move(test)](const Row& row) { return !test(row); };
    }

    std::vector<Token> tokens_;
    std::size_t at_ = 0;
    int depth_ = 0;
};

// ---------------------------------------------------------------- sorting
// The title as in library catalogues: without the article at its start.
std::string title_key(std::string_view title, std::string_view lang) {
    static const Regex english(R"((?:the|an?)[)" DORLI_RE_S "]+(?=[^" DORLI_RE_S "])");
    static const Regex french(R"((?:(?:les?|la|une?|des)[)" DORLI_RE_S R"(]+|l['\x{2019}])(?=[^)" DORLI_RE_S "])");
    static const Regex german(R"((?:der|die|das|eine?)[)" DORLI_RE_S "]+(?=[^" DORLI_RE_S "])");
    static const Regex spanish(R"((?:el|l[ao]s?|un[ao]?)[)" DORLI_RE_S "]+(?=[^" DORLI_RE_S "])");
    static const Regex italian(R"((?:(?:il|l[aeo]|i|gli|un[ao]?)[)" DORLI_RE_S R"(]+|l['\x{2019}])(?=[^)" DORLI_RE_S "])");
    static const Regex the("the[" DORLI_RE_S "]+(?=[^" DORLI_RE_S "])");
    const std::string folded = fold(title);
    const Text wide = from_utf8(folded);
    TextView text = wide;
    const std::size_t first = text.find_first_not_of(U"\u00ab\u201c\u201e\"'(\u2026. ");
    if (first != text.npos) text.remove_prefix(first);
    const Text code = lower(from_utf8(lang).substr(0, 2));
    const Regex& article = code == U"en"   ? english
                           : code == U"fr" ? french
                           : code == U"de" ? german
                           : code == U"es" ? spanish
                           : code == U"it" ? italian
                                           : the;
    if (const auto m = article.match(text)) text.remove_prefix(m->end());
    return to_utf8(text);
}

// 0 if it is none of the known ones.
int status_number(std::string_view status) {
    const auto i = std::find(statuses.begin(), statuses.end(), status);
    return i == statuses.end() ? 0 : static_cast<int>(i - statuses.begin()) + 1;
}

int compare_ties(const Row& a, const Row& b) {
    if (const int c = a.author_key.compare(b.author_key)) return c;
    if (const int c = a.series_key.compare(b.series_key)) return c;
    if (a.number_key != b.number_key) return a.number_key < b.number_key ? -1 : 1;
    return a.title_key.compare(b.title_key);
}

template <class Key>
void sort_by(std::vector<const Row*>& rows, bool reverse, Key key) {
    using Value = std::decay_t<decltype(key(*rows[0]))>;
    const auto end = std::stable_partition(rows.begin(), rows.end(), [&](const Row* r) { return key(*r) != Value{}; });
    std::stable_sort(rows.begin(), end, [&](const Row* a, const Row* b) {
        return reverse ? key(*b) < key(*a) : key(*a) < key(*b);
    });
}

}  // namespace

std::string fold(std::string_view text) {
    if (std::all_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
        std::string out(text);
        for (char& c : out) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        return out;
    }
    Text out = casefold(from_utf8(text));
    std::replace(out.begin(), out.end(), U'\u0451', U'\u0435');
    return to_utf8(out);
}

void set_keys(Row& row) {
    row.author_key = fold(row.sort);
    row.series_key = fold(row.series);
    row.title_key = title_key(row.title, row.lang);
    row.number_key = number_of(row.number).value_or(0);
}

RowTest compile_query(std::string_view query) { return Parser(tokens_of(from_utf8(query))).whole(); }

std::string exact_query(std::string_view field, std::string_view value) {
    std::string text(value);
    std::erase(text, '"');
    return std::string(field) + ":\"=" + text + "\"";
}

std::optional<Order> order_named(std::string_view name) {
    static constexpr std::array<std::string_view, 11> names = {"author", "title", "series", "format", "percent", "status",
                                                               "rating", "ai",    "year",   "added",  "opened"};
    const auto i = std::find(names.begin(), names.end(), name);
    return i == names.end() ? std::nullopt : std::optional(static_cast<Order>(i - names.begin()));
}

void sort_rows(std::vector<const Row*>& rows, Order order, bool reverse) {
    std::stable_sort(rows.begin(), rows.end(), [](const Row* a, const Row* b) { return compare_ties(*a, *b) < 0; });
    using Key = std::string_view;
    switch (order) {
        case Order::author: return sort_by(rows, reverse, [](const Row& r) { return Key(r.author_key); });
        case Order::title: return sort_by(rows, reverse, [](const Row& r) { return Key(r.title_key); });
        case Order::series: return sort_by(rows, reverse, [](const Row& r) { return Key(r.series_key); });
        case Order::format: return sort_by(rows, reverse, [](const Row& r) { return Key(r.format); });
        case Order::year: return sort_by(rows, reverse, [](const Row& r) { return Key(r.year); });
        case Order::status: return sort_by(rows, reverse, [](const Row& r) { return status_number(r.status); });
        case Order::percent: return sort_by(rows, !reverse, [](const Row& r) { return r.percent; });
        case Order::rating: return sort_by(rows, !reverse, [](const Row& r) { return r.rating; });
        case Order::ai: return sort_by(rows, !reverse, [](const Row& r) { return r.ai; });
        case Order::added: return sort_by(rows, !reverse, [](const Row& r) { return Key(r.added); });
        case Order::opened: return sort_by(rows, !reverse, [](const Row& r) { return Key(r.opened); });
    }
}

std::vector<Categories> categories(const std::vector<const Row*>& rows) {
    struct Source {
        const char *name, *field;
        const std::string Row::* text;
        std::string_view between;
    };
    static const std::array<Source, 6> sources = {{{"tags", "tag", &Row::tags, "\n"},
                                                   {"genres", "genre", &Row::genres, "\n"},
                                                   {"author", "author", &Row::authors, ", "},
                                                   {"series", "series", &Row::series, ""},
                                                   {"lang", "lang", &Row::lang, ""},
                                                   {"format", "format", &Row::format, ""}}};
    std::vector<Categories> out;
    for (const Source& s : sources) {
        std::unordered_map<std::string_view, int> count;
        for (const Row* row : rows) {
            std::string_view text = row->*s.text;
            while (!text.empty()) {
                const std::size_t end = s.between.empty() ? text.npos : text.find(s.between);
                if (end != 0) ++count[text.substr(0, end)];
                if (end == text.npos) break;
                text.remove_prefix(end + s.between.size());
            }
        }
        std::vector<std::pair<std::string, Category>> found;
        for (const auto& [value, books] : count) {
            found.push_back({fold(value), {std::string(value), books, exact_query(s.field, value)}});
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first < b.first : a.second.value < b.second.value;
        });
        Categories& all = out.emplace_back(Categories{s.name, {}});
        for (auto& f : found) all.values.push_back(std::move(f.second));
    }
    Categories& by_status = out.emplace_back(Categories{"status", {}});
    for (const std::string_view status : statuses) {
        const auto n = std::count_if(rows.begin(), rows.end(), [&](const Row* r) { return r->status == status; });
        if (n) by_status.values.push_back({std::string(status), static_cast<int>(n), "status:" + std::string(status)});
    }
    Categories& by_rating = out.emplace_back(Categories{"rating", {}});
    for (int rating = 5; rating > 0; --rating) {
        const auto n = std::count_if(rows.begin(), rows.end(), [&](const Row* r) { return r->rating == rating; });
        const std::string text = std::to_string(rating);
        if (n) by_rating.values.push_back({text, static_cast<int>(n), "rating:" + text});
    }
    return out;
}

}  // namespace dorli
