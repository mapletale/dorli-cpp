#include "assessment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "regex.h"
#include "text.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::array<const char*, 8> texts = {"verdict", "summary", "fame_note", "age_note", "for_whom", "not_for", "original_title", "model"};
constexpr std::array<const char*, 5> lists = {"strengths", "weaknesses", "awards", "content_warnings", "genres"};
constexpr std::array<const char*, 3> knowledge = {"good", "some", "none"};
constexpr std::array<const char*, 3> difficulty = {"easy", "medium", "hard"};
constexpr std::array<TextView, 8> no_value = {U"", U"null", U"none", U"n/a", U"unknown", U"-", U"\u2014", U"..."};

const Json& value_of(const Json& data, const char* key) {
    static const Json nothing;
    const auto i = data.is_object() ? data.find(key) : data.end();
    return data.is_object() && i != data.end() ? *i : nothing;
}

Text line(const Json& v, std::size_t limit = 1500) { return clean_line(v, limit); }

void add_new(std::vector<Text>& all, Text item) {
    if (!item.empty() && std::find(all.begin(), all.end(), item) == all.end()) all.push_back(std::move(item));
}

std::vector<Text> split(TextView text, TextView separators) {
    std::vector<Text> out;
    for (std::size_t from = 0;;) {
        const std::size_t to = text.find_first_of(separators, from);
        out.emplace_back(text.substr(from, to == text.npos ? to : to - from));
        if (to == text.npos) return out;
        from = to + 1;
    }
}

std::vector<Text> list(const Json& v, std::size_t limit = 300) {
    std::vector<Text> out;
    if (v.is_string()) {
        for (const Text& part : split(from_utf8(v.get_ref<const std::string&>()), U";\n")) add_new(out, line(to_utf8(part), limit));
    } else if (v.is_array()) {
        for (const Json& x : v) add_new(out, line(x, limit));
    }
    if (out.size() > 12) out.resize(12);
    return out;
}

Json strings(const std::vector<Text>& all) {
    Json out = Json::array();
    for (const Text& t : all) out.push_back(to_utf8(t));
    return out;
}

std::vector<Text> tags_of(const Json& v) {
    std::vector<Text> words, out;
    for (const Text& several : list(v, 400)) {
        for (const Text& one : split(several, U",")) add_new(words, line(to_utf8(one), 60));
    }
    if (words.size() > 12) words.resize(12);
    for (const Text& w : words) add_new(out, lower(strip(TextView(w).substr(0, 40), U" #.,")));
    if (out.size() > 10) out.resize(10);
    return out;
}

}  // namespace

Text clean_line(const Json& v, std::size_t limit, int depth) {
    static const Regex control("[\\x00-\\x1f\\x7f-\\x9f\\x{200b}\\x{200e}\\x{200f}\\x{202a}-\\x{202e}\\x{2066}-\\x{2069}\\x{feff}]");
    static const Regex spaces("[" DORLI_RE_S "]+");
    Text out;
    if (v.is_array() && depth < 5) {
        for (std::size_t i = 0; i < v.size() && i < 20; ++i) {
            const Text part = clean_line(v[i], limit, depth + 1);
            if (!part.empty()) out += (out.empty() ? U"" : U"; ") + part;
        }
    } else if (v.is_string()) {
        out = from_utf8(v.get_ref<const std::string&>());
    } else if (v.is_number()) {
        out = from_utf8(v.dump());
    }
    out = control.replace(out, U" ");
    for (std::size_t at; (at = out.find(U"**")) != out.npos;) out.erase(at, 2);
    out = strip(spaces.replace(out, U" "));
    if (std::find(no_value.begin(), no_value.end(), TextView(lower(out))) != no_value.end()) return {};
    if (out.size() > limit) out = Text(strip(TextView(out).substr(0, limit))) + U"...";
    return out;
}

std::optional<int> opinion(const Json& data, const char* key, int low, int high) {
    static const Regex number("(?<![" DORLI_RE_D ".])-?[" DORLI_RE_D "]+(?:[.,][" DORLI_RE_D "]+)?");
    const Json& v = value_of(data, key);
    if (!(v.is_string() || v.is_number()) || (v.is_number_float() && !(std::abs(v.get<double>()) < 1e6))) return std::nullopt;
    const Text text = from_utf8(v.is_string() ? v.get<std::string>() : v.dump());
    const auto m = number.search(text);
    if (!m || (*m)[0].size() > 8 || (*m)[0].starts_with(U"-")) return std::nullopt;
    double n = 0, part = 0;
    for (const char32_t c : (*m)[0]) {
        if (!is_digit(c)) {
            part = 1;
        } else if (part == 0) {
            n = n * 10 + digit_value(c);
        } else {
            n += digit_value(c) * (part /= 10);
        }
    }
    const int whole = static_cast<int>(n + 0.5);
    return low <= whole && whole <= high ? std::optional(whole) : std::nullopt;
}

Json checked_assessment(const Json& data) {
    static const Regex date("^[" DORLI_RE_D "]{4}-[" DORLI_RE_D "]{2}-[" DORLI_RE_D "]{2}$");
    Json out = Json::object();
    if (!data.is_object()) return out;
    const auto put = [&](const char* key, const Text& text) {
        if (!text.empty()) out[key] = to_utf8(text);
    };
    const auto put_list = [&](const char* key, const std::vector<Text>& all) {
        if (!all.empty()) out[key] = strings(all);
    };
    const auto put_word = [&](const char* key, const std::array<const char*, 3>& words) {
        // "none" is a value here, although it says that there is none elsewhere.
        const Json& v = value_of(data, key);
        const std::string word = to_utf8(lower(v.is_string() ? Text(strip(from_utf8(v.get<std::string>()))) : Text()));
        if (std::find(words.begin(), words.end(), word) != words.end()) out[key] = word;
    };
    const auto put_number = [&](const char* key, int low, int high) {
        if (const auto n = opinion(data, key, low, high)) out[key] = *n;
    };
    for (const char* key : texts) put(key, line(value_of(data, key), std::string_view(key) == "model" ? 100 : 1500));
    for (const char* key : lists) put_list(key, list(value_of(data, key)));
    put_list("tags", tags_of(value_of(data, "tags")));
    put_word("knowledge", knowledge);
    put_word("difficulty", difficulty);
    put_number("score", 1, 10);
    put_number("fame", 1, 5);
    put_number("age", 0, 21);
    put("first_published", line(value_of(data, "first_published"), 20));
    put("series", line(value_of(data, "series"), 200));
    if (out.contains("series")) put("number", line(value_of(data, "number"), 10));
    Json similar = Json::array();
    const Json& books = value_of(data, "similar");
    for (std::size_t i = 0; books.is_array() && i < books.size() && i < 10; ++i) {
        const Json from = books[i].is_object() ? books[i] : Json{{"title", books[i]}};
        Json book = Json::object();
        for (const char* key : {"title", "author", "why"}) {
            if (const Text t = line(value_of(from, key), 300); !t.empty()) book[key] = to_utf8(t);
        }
        if (book.contains("title")) similar.push_back(std::move(book));
    }
    if (!similar.empty()) out["similar"] = std::move(similar);
    if (const Text day = line(value_of(data, "date"), 10); !out.empty() && date.test(day)) put("date", day);
    return out;
}

}  // namespace dorli
