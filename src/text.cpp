#include "text.h"

#include <utf8proc.h>

#include <cstdlib>
#include <memory>

#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "encodings.h"
#include "json.h"
#include "unicode.h"

namespace dorli {

namespace {

utf8proc_category_t category(char32_t c) { return utf8proc_category(static_cast<utf8proc_int32_t>(c)); }

struct Entity {
    std::string_view name;
    char32_t first, second;
};

constexpr Entity entities[] = {
#include "entities.inc"
};

const Entity* entity(TextView name) {
    std::string key;
    for (const char32_t c : name) {
        if (c >= 0x80) return nullptr;
        key += static_cast<char>(c);
    }
    const auto* it = std::lower_bound(std::begin(entities), std::end(entities), key,
                                      [](const Entity& e, const std::string& k) { return e.name < k; });
    return it != std::end(entities) && it->name == key ? it : nullptr;
}

void append(Text& out, const Entity& e) {
    out += e.first;
    if (e.second) out += e.second;
}

// What old pages mean by &#128; to &#159;
constexpr char32_t old_codes[] = {
    0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
    0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};

void append_code(Text& out, char32_t code) {
    if (code == 0 || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000)) {
        out += U'\uFFFD';
    } else if (code >= 0x80 && code < 0xA0) {
        out += old_codes[code - 0x80];
    } else if (!((code < 0x20 && code != 9 && code != 10 && code != 12 && code != 13) || code == 0x7F ||
                 (code >= 0xFDD0 && code < 0xFDF0) || (code & 0xFFFE) == 0xFFFE)) {
        out += code;
    }
}

int hex_value(char32_t c) {
    if (c >= U'0' && c <= U'9') return static_cast<int>(c - U'0');
    c = ascii_lower(c);
    return c >= U'a' && c <= U'f' ? static_cast<int>(c - U'a') + 10 : -1;
}

}  // namespace

Text from_utf8(std::string_view text) {
    Text out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const CodePoint cp = decode(text, i);
        const bool stand_in = cp.value >= surrogate_shift + 0xDC80 && cp.value <= surrogate_shift + 0xDCFF;
        out += stand_in ? cp.value - surrogate_shift : cp.value;
        i += cp.size;
    }
    return out;
}

std::string to_utf8(TextView text) {
    std::string out;
    out.reserve(text.size());
    for (const char32_t c : text) append_utf8(out, c >= 0xD800 && c < 0xE000 ? c + surrogate_shift : c);
    return out;
}

std::string printable(std::string_view text) {
    Text out = from_utf8(text);
    for (char32_t& c : out) {
        if (c >= 0xD800 && c < 0xE000) c = U'?';
    }
    return to_utf8(out);
}

Text ascii(std::string_view text) { return {text.begin(), text.end()}; }

bool is_space(char32_t c) {
    if (c < 0x80) return c == 32 || (c >= 9 && c <= 13) || (c >= 28 && c <= 31);
    return c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 ||
           c == 0x202F || c == 0x205F || c == 0x3000;
}

bool is_alpha(char32_t c) {
    if (c < 0x80) return ascii_lower(c) >= U'a' && ascii_lower(c) <= U'z';
    const auto k = category(c);
    return k >= UTF8PROC_CATEGORY_LU && k <= UTF8PROC_CATEGORY_LO;
}

bool is_upper(char32_t c) { return category(c) == UTF8PROC_CATEGORY_LU; }

bool is_lower(char32_t c) { return category(c) == UTF8PROC_CATEGORY_LL || c == 0xAA || c == 0xBA; }

bool is_digit(char32_t c) { return category(c) == UTF8PROC_CATEGORY_ND; }

bool is_alnum(char32_t c) {
    if (is_alpha(c)) return true;
    const auto k = category(c);
    return k >= UTF8PROC_CATEGORY_ND && k <= UTF8PROC_CATEGORY_NO;
}

int digit_value(char32_t c) {
    if (c < 0x80) return static_cast<int>(c - U'0');
    // the digits of a script stand together, from zero to nine
    int n = 0;
    while (n < 9 && is_digit(c - static_cast<char32_t>(n) - 1)) ++n;
    return n;
}

Text lower(TextView s) {
    Text out;
    out.reserve(s.size());
    for (const char32_t c : s) {
        if (c < 0x80) {
            out += ascii_lower(c);
        } else if (c == 0x130) {
            out += U"i\u0307";
        } else {
            out += static_cast<char32_t>(utf8proc_tolower(static_cast<utf8proc_int32_t>(c)));
        }
    }
    return out;
}

Text upper(TextView s) {
    Text out(s);
    for (char32_t& c : out) c = static_cast<char32_t>(utf8proc_toupper(static_cast<utf8proc_int32_t>(c)));
    return out;
}

Text nfc(TextView s) {
    const std::string text = to_utf8(s);
    utf8proc_uint8_t* out = nullptr;
    const auto n = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(text.data()), static_cast<utf8proc_ssize_t>(text.size()), &out,
                                static_cast<utf8proc_option_t>(UTF8PROC_STABLE | UTF8PROC_COMPOSE));
    const std::unique_ptr<utf8proc_uint8_t, void (*)(void*)> owner(out, std::free);
    return n < 0 ? Text(s) : from_utf8({reinterpret_cast<const char*>(out), static_cast<std::size_t>(n)});
}

Text casefold(TextView s) {
    Text out;
    for (const char32_t c : s) {
        utf8proc_int32_t folded[8];
        int last = 0;
        const auto n = utf8proc_decompose_char(static_cast<utf8proc_int32_t>(c), folded, 8, UTF8PROC_CASEFOLD, &last);
        if (n <= 0 || n > 8) {
            out += c;
        } else {
            for (utf8proc_ssize_t i = 0; i < n; ++i) out += static_cast<char32_t>(folded[i]);
        }
    }
    return out;
}

TextView lstrip(TextView s) {
    while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
    return s;
}

TextView rstrip(TextView s) {
    while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
    return s;
}

TextView strip(TextView s) { return lstrip(rstrip(s)); }

TextView strip(TextView s, TextView chars) {
    const std::size_t a = s.find_first_not_of(chars);
    return a == s.npos ? TextView() : s.substr(a, s.find_last_not_of(chars) - a + 1);
}

std::vector<Text> split_lines(TextView s) {
    std::vector<Text> out;
    for (std::size_t from = 0;;) {
        const std::size_t to = s.find(U'\n', from);
        out.emplace_back(s.substr(from, to == s.npos ? s.npos : to - from));
        if (to == s.npos) return out;
        from = to + 1;
    }
}

namespace {

template <class Inside>
std::vector<Text> runs(TextView s, Inside inside) {
    std::vector<Text> out;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t end = i;
        while (end < s.size() && inside(s[end])) ++end;
        if (end > i) out.emplace_back(s.substr(i, end - i));
        i = end + 1;
    }
    return out;
}

}  // namespace

std::vector<Text> split_words(TextView s) {
    return runs(s, [](char32_t c) { return !is_space(c); });
}

std::vector<Text> word_runs(TextView s) { return runs(s, is_word_char); }

Text join(const std::vector<Text>& parts, TextView between) {
    Text out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += between;
        out += parts[i];
    }
    return out;
}

Text replace_all(TextView s, TextView what, TextView with) {
    Text out;
    for (std::size_t from = 0;;) {
        const std::size_t at = s.find(what, from);
        out += s.substr(from, at == s.npos ? s.npos : at - from);
        if (at == s.npos) return out;
        out += with;
        from = at + what.size();
    }
}

bool ends_with_any(TextView s, std::initializer_list<TextView> ends) {
    return std::any_of(ends.begin(), ends.end(), [&](TextView e) { return s.ends_with(e); });
}

Text expand_tabs(TextView s, std::size_t width) {
    Text out;
    std::size_t column = 0;
    for (const char32_t c : s) {
        if (c == U'\t') {
            const std::size_t n = width - column % width;
            out.append(n, U' ');
            column += n;
        } else {
            out += c;
            column = c == U'\n' || c == U'\r' ? 0 : column + 1;
        }
    }
    return out;
}

bool starts_ascii(TextView s, std::string_view what, std::size_t at) {
    if (at > s.size() || s.size() - at < what.size()) return false;
    for (std::size_t i = 0; i < what.size(); ++i) {
        if (ascii_lower(s[at + i]) != ascii_lower(static_cast<unsigned char>(what[i]))) return false;
    }
    return true;
}

std::size_t find_ascii(TextView s, std::string_view what, std::size_t from) {
    for (std::size_t i = from; i + what.size() <= s.size(); ++i) {
        if (starts_ascii(s, what, i)) return i;
    }
    return s.npos;
}

bool is_entity(TextView name) { return entity(name) != nullptr; }

Text unescape_html(TextView s) {
    Text out;
    for (std::size_t i = 0;;) {
        const std::size_t at = s.find(U'&', i);
        out += s.substr(i, at == s.npos ? s.npos : at - i);
        if (at == s.npos) return out;
        i = at + 1;
        if (i < s.size() && s[i] == U'#') {
            const bool hex = i + 1 < s.size() && (s[i + 1] == U'x' || s[i + 1] == U'X');
            std::size_t p = i + (hex ? 2 : 1);
            const std::size_t first = p;
            char32_t code = 0;
            for (; p < s.size(); ++p) {
                const int digit = hex_value(s[p]);
                if (digit < 0 || (!hex && digit > 9)) break;
                code = std::min<char32_t>(code * (hex ? 16 : 10) + static_cast<char32_t>(digit), 0x110000);
            }
            if (p == first) {
                out += U'&';
                continue;
            }
            append_code(out, code);
            i = p + (p < s.size() && s[p] == U';' ? 1 : 0);
            continue;
        }
        std::size_t p = i;
        while (p < s.size() && p - i < 32 && TextView(U"\t\n\f <&#;").find(s[p]) == s.npos) ++p;
        if (p == i) {
            out += U'&';
            continue;
        }
        if (p < s.size() && s[p] == U';') ++p;
        const TextView name = s.substr(i, p - i);
        i = p;
        const Entity* found = entity(name);
        std::size_t used = name.size();
        while (!found && used > 2) found = entity(name.substr(0, --used));
        if (found) {
            append(out, *found);
            out += name.substr(used);
        } else {
            out += U'&';
            out += name;
        }
    }
}

Text replace_tags(TextView s, TextView with) {
    Text out;
    for (std::size_t i = 0;;) {
        const std::size_t open = s.find(U'<', i);
        const std::size_t close = open == s.npos ? s.npos : s.find(U'>', open + 1);
        if (close == s.npos) return out += s.substr(i);
        if (close == open + 1) {            // "<>" is not a tag
            out += s.substr(i, close + 1 - i);
            i = close + 1;
            continue;
        }
        out += s.substr(i, open - i);
        i = close + 1;
        out += with;
    }
}

Text unquote(TextView s) {
    if (s.find(U'%') == s.npos) return Text(s);
    Text out;
    std::string bytes;          // between the characters that are not ASCII
    const auto flush = [&] {
        out += decode_text(bytes, "utf-8", OnError::replace);
        bytes.clear();
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        const int high = i + 2 < s.size() ? hex_value(s[i + 1]) : -1;
        const int low = i + 2 < s.size() ? hex_value(s[i + 2]) : -1;
        if (s[i] >= 0x80) {
            flush();
            out += s[i];
        } else if (s[i] == U'%' && high >= 0 && low >= 0) {
            bytes += static_cast<char>(high * 16 + low);
            i += 2;
        } else {
            bytes += static_cast<char>(s[i]);
        }
    }
    flush();
    return out;
}

Text path_dir(TextView path) {
    const std::size_t cut = path.rfind(U'/');
    if (cut == path.npos) return {};
    const TextView head = path.substr(0, cut + 1);
    const std::size_t last = head.find_last_not_of(U'/');
    return Text(last == head.npos ? head : head.substr(0, last + 1));
}

Text path_join(TextView folder, TextView path) {
    if (path.starts_with(U'/') || folder.empty()) return Text(path);
    Text out(folder);
    if (!folder.ends_with(U'/')) out += U'/';
    return out += path;
}

Text path_normal(TextView path) {
    if (path.empty()) return U".";
    Text root;
    if (path.starts_with(U'/')) root = path.starts_with(U"//") && !path.starts_with(U"///") ? U"//" : U"/";
    std::vector<Text> parts;
    for (std::size_t from = 0; from <= path.size();) {
        const std::size_t to = std::min(path.find(U'/', from), path.size());
        const TextView part = path.substr(from, to - from);
        from = to + 1;
        if (part.empty() || part == U".") continue;
        if (part != U".." || (root.empty() && parts.empty()) || (!parts.empty() && parts.back() == U"..")) {
            parts.emplace_back(part);
        } else if (!parts.empty()) {
            parts.pop_back();
        }
    }
    root += join(parts, U"/");
    return root.empty() ? Text(U".") : root;
}

}  // namespace dorli
