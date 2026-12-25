#include "html_parser.h"

#include <algorithm>
#include <iterator>

namespace dorli {

namespace {

constexpr auto npos = TextView::npos;

bool is_letter(char32_t c) { return ascii_lower(c) >= U'a' && ascii_lower(c) <= U'z'; }
bool is_gap(char32_t c) { return c == U' ' || c == U'\t' || c == U'\n' || c == U'\r' || c == U'\f'; }

std::size_t skip_gaps(TextView s, std::size_t i) {
    while (i < s.size() && is_gap(s[i])) ++i;
    return i;
}

// Gaps and slashes; with last_slash, a slash right before ">" stays.
std::size_t skip_slashes(TextView s, std::size_t i, bool last_slash) {
    while (i < s.size() && (is_gap(s[i]) || (s[i] == U'/' && !(last_slash && i + 1 < s.size() && s[i + 1] == U'>')))) ++i;
    return i;
}

std::size_t name_end(TextView s, std::size_t i) {
    while (i < s.size() && !is_gap(s[i]) && s[i] != U'/' && s[i] != U'>') ++i;
    return i;
}

struct Piece {
    std::size_t name_from, name_to, value_from = npos, value_to = npos, end;
};

// The attribute at i, with its value if it has a whole one.
std::optional<Piece> attribute_at(TextView s, std::size_t i) {
    if (i == 0 || i >= s.size()) return std::nullopt;
    const char32_t before = s[i - 1];
    if (!is_gap(before) && before != U'/' && before != U'"' && before != U'\'') return std::nullopt;
    if (is_gap(s[i]) || s[i] == U'/' || s[i] == U'>') return std::nullopt;
    std::size_t to = i + 1;
    while (to < s.size() && !is_gap(s[to]) && s[to] != U'/' && s[to] != U'>' && s[to] != U'=') ++to;
    Piece p{i, to, npos, npos, to};
    const std::size_t sign = skip_gaps(s, to);
    if (sign >= s.size() || s[sign] != U'=') return p;
    const std::size_t from = skip_gaps(s, sign + 1);
    if (from < s.size() && (s[from] == U'"' || s[from] == U'\'')) {
        const std::size_t close = s.find(s[from], from + 1);
        if (close != npos) {
            p.value_from = from;
            p.value_to = p.end = close + 1;
        } else if (from > sign + 1) {           // an open quote after a space: the value is empty
            p.value_from = p.value_to = p.end = from - 1;
        }
        return p;
    }
    std::size_t end = from;
    while (end < s.size() && !is_gap(s[end]) && s[end] != U'>') ++end;
    p.value_from = from;
    p.value_to = p.end = end;
    return p;
}

// After "-->" or "--!>".
std::size_t comment_end(TextView s, std::size_t i) {
    for (i = s.find(U"--", i); i != npos; i = s.find(U"--", i + 1)) {
        const TextView rest = s.substr(i + 2, 2);
        if (rest.starts_with(U'>')) return i + 3;
        if (rest == U"!>") return i + 4;
    }
    return npos;
}

// The end of the tag whose name starts at i, or npos if the page ends before.
std::size_t tag_end(TextView s, std::size_t i) {
    i = skip_slashes(s, name_end(s, i), false);
    while (const auto a = attribute_at(s, i)) i = skip_slashes(s, a->end, false);
    if (i < s.size() && s[i] == U'>') ++i;
    return s[i - 1] == U'>' ? i : npos;
}

// Entities in attributes are often parts of addresses: "?a=1&copy=2" has none.
Text unescape_value(TextView s) {
    Text out;
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] != U'&') {
            out += s[i++];
            continue;
        }
        std::size_t to = i + 1;
        const bool number = to < s.size() && s[to] == U'#';
        const auto many = [&](auto good) {
            const std::size_t from = to;
            while (to < s.size() && good(s[to])) ++to;
            return to > from;
        };
        const auto digit = [](char32_t c) { return c >= U'0' && c <= U'9'; };
        const auto hex = [&](char32_t c) { return digit(c) || (ascii_lower(c) >= U'a' && ascii_lower(c) <= U'f'); };
        bool found = false;
        if (number) {
            ++to;
            if (to < s.size() && ascii_lower(s[to]) == U'x') {
                ++to;
                found = many(hex);
            } else {
                found = many(digit);
            }
        } else if (to < s.size() && is_letter(s[to])) {
            found = many([&](char32_t c) { return is_letter(c) || digit(c); });
        }
        if (!found) {
            out += s[i++];
            continue;
        }
        const bool closed = to < s.size() && s[to] == U';';
        const bool equals = to < s.size() && s[to] == U'=';
        if (closed || equals) ++to;
        const TextView ref = s.substr(i, to - i);
        i = to;
        if (number || (!equals && is_entity(ref.substr(1)))) {
            out += unescape_html(ref);
        } else {
            out += ref;
        }
    }
    return out;
}

}  // namespace

TextView attribute(const std::vector<Attribute>& attributes, TextView name) {
    const auto it = std::find_if(attributes.rbegin(), attributes.rend(), [&](const Attribute& a) { return a.name == name; });
    return it == attributes.rend() ? TextView() : TextView(it->value);
}

void HtmlParser::parse(TextView page) {
    page_ = page;
    at_ = 0;
    raw_.reset();
    escapable_ = true;
    go_ahead(false);
    go_ahead(true);
}

void HtmlParser::give(std::size_t from, std::size_t to) {
    const TextView text = page_.substr(from, to - from);
    characters(escapable_ ? unescape_html(text) : Text(text));
}

// Where the end tag of raw_ starts.
std::size_t HtmlParser::raw_end(std::size_t from) const {
    if (*raw_ == U"plaintext") return page_.size();
    for (std::size_t i = page_.find(U"</", from); i != npos; i = page_.find(U"</", i + 1)) {
        const std::size_t end = i + 2 + raw_->size();
        if (end >= page_.size()) return npos;
        const bool same = std::equal(raw_->begin(), raw_->end(), page_.begin() + static_cast<std::ptrdiff_t>(i) + 2,
                                     [](char32_t a, char32_t b) { return a == ascii_lower(b); });
        if (same && (is_gap(page_[end]) || page_[end] == U'/' || page_[end] == U'>')) return i;
    }
    return npos;
}

void HtmlParser::go_ahead(bool end) {
    const TextView page = page_;
    const std::size_t n = page.size();
    std::size_t i = at_;
    while (i < n) {
        std::size_t j;
        if (!raw_) {
            j = page.find(U'<', i);
            if (j == npos) {
                // Is there an entity at the very end that may not be whole?
                const std::size_t from = std::max(i, n > 34 ? n - 34 : 0);
                const std::size_t amp = page.rfind(U'&');
                if (amp != npos && amp >= from && page.find_first_of(U"\t\n\r\f ;", amp) == npos) break;
                j = n;
            }
        } else {
            j = raw_end(i);
            if (j == npos) break;
        }
        if (i < j) give(i, j);
        i = j;
        if (i == n) break;
        const TextView rest = page.substr(i);
        const bool letter = rest.size() > 1 && is_letter(rest[1]);
        std::size_t k = npos;
        const auto after = [&](std::size_t close, std::size_t size) { return close == npos ? npos : close + size; };
        if (letter) {
            k = parse_start_tag(i);
        } else if (rest.starts_with(U"</")) {
            k = parse_end_tag(i);
        } else if (rest.starts_with(U"<!--")) {
            if (rest.substr(4).starts_with(U">")) {
                k = i + 5;
            } else if (rest.substr(4).starts_with(U"->")) {
                k = i + 6;
            } else {
                k = comment_end(page, i + 4);
            }
        } else if (rest.starts_with(U"<![CDATA[")) {
            k = after(page.find(U"]]>", i + 9), 3);
        } else if (rest.starts_with(U"<!") || rest.starts_with(U"<?")) {
            k = after(page.find(U'>', i + (starts_ascii(rest, "<!doctype") ? 9 : 2)), 1);
        } else if (i + 1 < n || end) {
            characters(U"<");
            k = i + 1;
        } else {
            break;
        }
        if (k == npos) {
            if (!end) break;
            if (rest == U"</") characters(U"</");
            k = n;
        }
        i = k;
    }
    if (end && i < n) {
        give(i, n);
        i = n;
    }
    at_ = i;
}

std::size_t HtmlParser::parse_start_tag(std::size_t i) {
    const std::size_t end = tag_end(page_, i + 1);
    if (end == npos) return npos;
    std::size_t k = name_end(page_, i + 1);
    const Text tag = lower(page_.substr(i + 1, k - i - 1));
    k = skip_slashes(page_, k, true);
    std::vector<Attribute> attributes;
    while (k < end) {
        const auto a = attribute_at(page_, k);
        if (!a) break;
        Attribute one{lower(page_.substr(a->name_from, a->name_to - a->name_from)), {}};
        if (a->value_from != npos) {
            TextView value = page_.substr(a->value_from, a->value_to - a->value_from);
            if (!value.empty() && (value[0] == U'"' || value[0] == U'\'') && value.back() == value[0]) {
                value = value.size() > 1 ? value.substr(1, value.size() - 2) : TextView();
            }
            one.value = unescape_value(value);
        }
        attributes.push_back(std::move(one));
        k = skip_slashes(page_, a->end, true);
    }
    const TextView close = k < end ? strip(page_.substr(k, end - k)) : TextView();
    if (close != U">" && close != U"/>") {
        characters(Text(page_.substr(i, end - i)));
        return end;
    }
    if (close == U"/>") {
        empty_tag(tag, attributes);
        return end;
    }
    start_tag(tag, attributes);
    static constexpr TextView raw[] = {U"script", U"style", U"xmp", U"iframe", U"noembed", U"noframes", U"plaintext"};
    if (std::find(std::begin(raw), std::end(raw), tag) != std::end(raw)) {
        raw_ = tag;
        escapable_ = false;
    } else if (tag == U"textarea" || tag == U"title") {
        raw_ = tag;
        escapable_ = true;
    }
    return end;
}

std::size_t HtmlParser::parse_end_tag(std::size_t i) {
    const std::size_t close = page_.find(U'>', i + 2);
    if (close == npos) return npos;
    if (!is_letter(page_[i + 2])) return close + 1;
    const std::size_t end = tag_end(page_, i + 2);
    if (end == npos) return npos;
    end_tag(lower(page_.substr(i + 2, name_end(page_, i + 2) - i - 2)));
    raw_.reset();
    escapable_ = true;
    return end;
}

}  // namespace dorli
