#include "loose_json.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "regex.h"

namespace dorli {

namespace {

struct Broken {};

// The character of an escape \uXXXX and its length after the backslash. Halves of a pair that are alone are no text.
std::pair<char32_t, std::size_t> escaped(TextView text, std::size_t at) {
    const auto code = [&](std::size_t from) -> std::optional<char32_t> {
        if (from + 6 > text.size() || text[from] != U'\\' || text[from + 1] != U'u') return std::nullopt;
        char32_t out = 0;
        for (std::size_t i = from + 2; i < from + 6; ++i) {
            const char32_t c = ascii_lower(text[i]);
            if (!((c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'f'))) return std::nullopt;
            out = out * 16 + (c <= U'9' ? c - U'0' : c - U'a' + 10);
        }
        return out;
    };
    const auto first = code(at);
    if (!first) return {0, 0};
    if (*first < 0xd800 || *first > 0xdfff) return {*first, 6};
    const auto second = *first < 0xdc00 ? code(at + 6) : std::nullopt;
    if (second && *second >= 0xdc00 && *second <= 0xdfff) return {0x10000 + ((*first - 0xd800) << 10) + (*second - 0xdc00), 12};
    return {U' ', 6};
}

Json number(double n) { return std::isfinite(n) ? Json(n) : Json(nullptr); }

// ---------------------------------------------------------------- without mistakes
class Strict {
public:
    Strict(TextView text, std::size_t from, std::size_t& steps) : text_(text), at_(from), steps_(steps) {}

    Json value(int depth = 0) {
        skip();
        const char32_t c = peek();
        if (depth > 30) throw Broken();
        if (c == U'{' || c == U'[') return group(c, depth);
        if (c == U'"') return to_utf8(string());
        if (word("null")) return nullptr;
        if (word("true")) return true;
        if (word("false")) return false;
        return digits();
    }
    std::size_t at() const { return at_; }

private:
    char32_t peek() {
        if (steps_ == 0 || at_ >= text_.size()) throw Broken();
        --steps_;
        return text_[at_];
    }
    void skip() {
        for (char32_t c = peek(); c == U' ' || c == U'\n' || c == U'\r' || c == U'\t'; c = peek()) ++at_;
    }
    bool word(std::string_view what) {
        for (std::size_t i = 0; i < what.size(); ++i) {
            if (at_ + i >= text_.size() || text_[at_ + i] != static_cast<unsigned char>(what[i])) return false;
        }
        at_ += what.size();
        return true;
    }
    Json group(char32_t opening, int depth) {
        const bool object = opening == U'{';
        const char32_t closing = object ? U'}' : U']';
        Json out = object ? Json::object() : Json::array();
        ++at_;
        skip();
        if (peek() == closing) {
            ++at_;
            return out;
        }
        while (true) {
            if (object) {
                skip();
                if (peek() != U'"') throw Broken();
                const std::string key = to_utf8(string());
                skip();
                if (peek() != U':') throw Broken();
                ++at_;
                out[key] = value(depth + 1);
            } else {
                out.push_back(value(depth + 1));
            }
            skip();
            const char32_t c = peek();
            ++at_;
            if (c == closing) return out;
            if (c != U',') throw Broken();
        }
    }
    Text string() {
        Text out;
        for (++at_;; ++at_) {
            char32_t c = peek();
            if (c == U'"') break;
            if (c == U'\\') {
                static constexpr TextView letters = U"\"\\/bfnrt", meaning = U"\"\\/\b\f\n\r\t";
                if (const auto [code, length] = escaped(text_, at_); length > 0) {
                    out += code;
                    at_ += length - 1;
                    continue;
                }
                ++at_;
                const std::size_t i = letters.find(peek());
                if (i == letters.npos) throw Broken();
                c = meaning[i];
            }
            out += c;
        }
        ++at_;
        return out;
    }
    Json digits() {
        static const Regex form(R"(-?(?:0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?)");
        const auto m = form.match(text_.substr(at_, 400));
        if (!m || m->end() == 0) throw Broken();
        at_ += m->end();
        const std::string s = to_utf8((*m)[0]);
        if (!m->has(1) && !m->has(2) && s.size() < 19) return static_cast<std::int64_t>(std::strtoll(s.c_str(), nullptr, 10));
        return number(std::strtod(s.c_str(), nullptr));
    }

    TextView text_;
    std::size_t at_;
    std::size_t& steps_;
};

// ---------------------------------------------------------------- with mistakes
constexpr TextView openers = U"\"\u201c\u201d\u201e\u00ab";

bool is_gap(char32_t c) { return is_space(c) || c == 0x200b || c == 0xfeff; }

class Loose {
public:
    Loose(TextView text, std::size_t from) : text_(text), at_(from) {}

    Json value(int depth = 0) {
        const char32_t c = peek();
        if (depth > 12) throw Broken();
        if (c == U'{' || c == U'[') return group(c, depth);
        if (c != 0 && openers.find(c) != openers.npos) return to_utf8(string(c));
        const std::size_t from = at_;
        while (at_ < text_.size() && !is_space(text_[at_]) && TextView(U",:{}[]\"").find(text_[at_]) == TextView::npos) ++at_;
        if (at_ == from) {
            if (c == 0 || c == U',' || c == U'}' || c == U']') return nullptr;      // "age": , or the end
            throw Broken();
        }
        return meaning(text_.substr(from, at_ - from));
    }
    std::size_t at() const { return at_; }
    bool cut() const { return cut_; }

private:
    static Json meaning(TextView word) {
        static const Regex whole("^[+-]?[" DORLI_RE_D "]+$"), part("^[+-]?(?:[0-9]+\\.[0-9]*|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?$");
        const Text small = lower(word);
        if (small == U"null" || small == U"none") return nullptr;
        if (small == U"true" || small == U"false") return small == U"true";
        if (word.size() < 400 && part.test(word)) return number(std::strtod(to_utf8(word).c_str(), nullptr));
        if (word.size() < 19 && whole.test(word)) {
            std::int64_t n = 0;
            for (const char32_t c : word) n = is_digit(c) ? n * 10 + digit_value(c) : n;
            return word[0] == U'-' ? -n : n;
        }
        return to_utf8(word);
    }
    // The next character that says something; 0 at the end.
    char32_t peek() {
        while (at_ < text_.size()) {
            const char32_t c = text_[at_], next = at_ + 1 < text_.size() ? text_[at_ + 1] : 0;
            if (is_gap(c)) {
                ++at_;
            } else if (c == U'/' && next == U'/') {
                at_ = std::min(text_.find(U'\n', at_), text_.size());
            } else if (const std::size_t end = c == U'/' && next == U'*' ? text_.find(U"*/", at_ + 2) : text_.npos; end != text_.npos) {
                at_ = end + 2;
            } else {
                return c;
            }
        }
        cut_ = true;
        return 0;
    }
    Json group(char32_t opening, int depth) {
        Json out = opening == U'{' ? Json::object() : Json::array();
        ++at_;
        while (true) {
            const char32_t c = peek();
            if (c == 0) return out;
            if (c == U',') {
                ++at_;
            } else if (c == U'}' || c == U']') {
                ++at_;
                return out;
            } else if (opening == U'[') {
                out.push_back(value(depth + 1));
            } else {
                const Json key = value(depth + 1);
                if (peek() != U':') {
                    if (cut_) return out;
                    throw Broken();
                }
                ++at_;
                Json v = value(depth + 1);
                if (key.is_string()) out[key.get<std::string>()] = std::move(v);
            }
        }
    }
    // What may follow the closing quote of a string: the end, one of ":}]", a comma before something that can begin a
    // value, or a new line with a new string.
    bool ends_string(std::size_t at) const {
        const auto after_gap = [&](std::size_t i) {
            while (i < text_.size() && is_gap(text_[i])) ++i;
            return i;
        };
        const std::size_t next = after_gap(at);
        if (next == text_.size() || TextView(U":}]").find(text_[next]) != TextView::npos) return true;
        if (text_[next] != U',') {
            const auto line = std::find(text_.begin() + static_cast<std::ptrdiff_t>(at), text_.begin() + static_cast<std::ptrdiff_t>(next), U'\n');
            return line != text_.begin() + static_cast<std::ptrdiff_t>(next) &&
                   TextView(U"\"\u201c\u201d\u201e").find(text_[next]) != TextView::npos;
        }
        const TextView rest = text_.substr(after_gap(next + 1));
        if (rest.empty() || rest.starts_with(U"//") || openers.find(rest[0]) != openers.npos || TextView(U"{}[]-").find(rest[0]) != TextView::npos ||
            is_digit(rest[0])) {
            return true;
        }
        for (const TextView word : {TextView(U"null"), TextView(U"true"), TextView(U"false"), TextView(U"None"), TextView(U"True"), TextView(U"False")}) {
            if (rest.starts_with(word) && (rest.size() == word.size() || !is_word_char(rest[word.size()]))) return true;
        }
        return false;
    }
    Text string(char32_t opening) {
        const TextView closing = opening == U'"' ? U"\"\u201d\u201c" : opening == U'\u201c' ? U"\u201d\"\u201c"
                                 : opening == U'\u201d' ? U"\u201d\"" : opening == U'\u201e' ? U"\u201c\u201d\"" : U"\u00bb\"";
        Text out;
        for (std::size_t i = at_ + 1; i < text_.size(); ++i) {
            const char32_t c = text_[i];
            if (c == U'\\' && i + 1 < text_.size()) {
                if (const auto [code, length] = escaped(text_, i); length > 0) {
                    out += code;
                    i += length - 1;
                    continue;
                }
                const char32_t e = text_[++i];
                if (e == U'n') {
                    out += U'\n';
                } else if (e == U't') {
                    out += U' ';
                } else if (e != U'r' && e != U'b' && e != U'f') {
                    out += e;
                }
                continue;
            }
            if (closing.find(c) != closing.npos && ends_string(i + 1)) {
                at_ = i + 1;
                return out;
            }
            out += c;
        }
        at_ = text_.size();
        cut_ = true;
        return out;
    }

    TextView text_;
    std::size_t at_;
    bool cut_ = false;
};

}  // namespace

std::optional<LooseJson> loose_json(TextView text, std::size_t from) {
    Loose parser(text, from);
    try {
        Json value = parser.value();
        return LooseJson{std::move(value), parser.at(), parser.cut()};
    } catch (const Broken&) {
        return std::nullopt;
    }
}

std::optional<LooseJson> strict_json(TextView text, std::size_t from, std::size_t& steps) {
    Strict parser(text, from, steps);
    try {
        Json value = parser.value();
        return LooseJson{std::move(value), parser.at(), false};
    } catch (const Broken&) {
        steps -= std::min<std::size_t>(steps, 2000);        // the way back takes time too
        return std::nullopt;
    }
}

}  // namespace dorli
