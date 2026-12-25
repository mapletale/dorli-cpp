#include "unicode.h"

#include <utf8proc.h>

#include <algorithm>
#include <array>

namespace dorli {

namespace {

constexpr int tab_width = 4;
constexpr char32_t emoji_style = 0xFE0F;

bool is_flag_letter(char32_t cp) { return cp >= 0x1F1E6 && cp <= 0x1F1FF; }
bool is_skin_tone(char32_t cp) { return cp >= 0x1F3FB && cp <= 0x1F3FF; }

utf8proc_category_t category(char32_t cp) { return utf8proc_category(static_cast<utf8proc_int32_t>(cp)); }

// Letters and signs that never join their neighbours of the same kind. Most of the text of a book is made of
// them, so the slow rules are needed only around the others.
bool is_plain(char32_t cp) {
    return (cp >= 0x20 && cp < 0x7F) || (cp >= 0xAE && cp < 0x300) || (cp >= 0x400 && cp <= 0x482) ||
           (cp >= 0x48A && cp < 0x530) || (cp >= 0x2010 && cp < 0x2028) || (cp >= 0x2500 && cp < 0x25A0);
}

CodePoint before(std::string_view text, std::size_t pos) {
    std::size_t start = pos - 1;
    while (start > 0 && pos - start < 4 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
    const CodePoint cp = decode(text, start);
    if (start + cp.size == pos) return cp;
    return {0xFFFD, 1, false};
}

}  // namespace

std::size_t utf8_length(unsigned char first) {
    if (first < 0x80) return 1;
    if (first >= 0xC2 && first <= 0xDF) return 2;
    if (first >= 0xE0 && first <= 0xEF) return 3;
    if (first >= 0xF0 && first <= 0xF4) return 4;
    return 0;
}

CodePoint decode(std::string_view text, std::size_t pos) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[pos + i]); };
    const std::size_t n = utf8_length(byte(0));
    if (n == 1) return {byte(0), 1, true};
    if (n == 0 || pos + n > text.size()) return {0xFFFD, 1, false};
    char32_t cp = byte(0) & (0x7Fu >> n);
    for (std::size_t i = 1; i < n; ++i) {
        if ((byte(i) & 0xC0) != 0x80) return {0xFFFD, 1, false};
        cp = (cp << 6) | (byte(i) & 0x3Fu);
    }
    const bool too_long = (n == 3 && cp < 0x800) || (n == 4 && cp < 0x10000);
    if (too_long || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) return {0xFFFD, 1, false};
    return {cp, n, true};
}

void append_utf8(std::string& out, char32_t cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::string valid_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const CodePoint cp = decode(text, i);
        if (cp.valid) {
            out.append(text, i, cp.size);
        } else {
            append_utf8(out, 0xFFFD);
        }
        i += cp.size;
    }
    return out;
}

std::size_t next_char(std::string_view text, std::size_t pos) {
    if (pos >= text.size()) return text.size();
    CodePoint left = decode(text, pos);
    pos += left.size;
    utf8proc_int32_t state = 0;
    while (pos < text.size()) {
        const CodePoint right = decode(text, pos);
        if (is_plain(left.value) && is_plain(right.value)) break;
        if (utf8proc_grapheme_break_stateful(static_cast<utf8proc_int32_t>(left.value),
                                             static_cast<utf8proc_int32_t>(right.value), &state)) {
            break;
        }
        left = right;
        pos += right.size;
    }
    return pos;
}

std::size_t char_start(std::string_view text, std::size_t pos) {
    if (pos >= text.size()) return text.size();
    // Go back to a place that is surely a bound: between two plain characters or after a line break.
    std::size_t safe = pos;
    while (safe > 0 && (static_cast<unsigned char>(text[safe]) & 0xC0) == 0x80 && pos - safe < 3) --safe;
    if (decode(text, safe).size <= pos - safe) safe = pos;      // stray bytes are characters of their own
    CodePoint right = decode(text, safe);
    while (safe > 0) {
        const CodePoint left = before(text, safe);
        if (left.value == '\n' || (is_plain(left.value) && is_plain(right.value))) break;
        safe -= left.size;
        right = left;
    }
    for (std::size_t end = next_char(text, safe); end <= pos; end = next_char(text, safe)) safe = end;
    return safe;
}

std::size_t prev_char(std::string_view text, std::size_t pos) {
    return pos == 0 ? 0 : char_start(text, std::min(pos, text.size()) - 1);
}

int char_width(std::string_view cluster) {
    if (cluster.empty()) return 0;
    const CodePoint first = decode(cluster, 0);
    if (first.size == cluster.size()) {
        if (is_plain(first.value)) return 1;
        if (first.value == '\t') return tab_width;
        const auto kind = category(first.value);
        if (kind == UTF8PROC_CATEGORY_CC) return first.value < 0x80 ? 2 : 1;
        // Alone these are invisible: they are drawn as a sign, see shown().
        if (kind == UTF8PROC_CATEGORY_CF || kind == UTF8PROC_CATEGORY_ZL || kind == UTF8PROC_CATEGORY_ZP) return 1;
        return std::max(1, utf8proc_charwidth(static_cast<utf8proc_int32_t>(first.value)));
    }
    if (cluster == "\r\n") return 2;
    int sum = 0;
    for (std::size_t i = 0; i < cluster.size();) {
        const CodePoint cp = decode(cluster, i);
        if (cp.value == emoji_style || (i > 0 && (is_flag_letter(cp.value) || is_skin_tone(cp.value)))) return 2;
        sum += std::max(0, utf8proc_charwidth(static_cast<utf8proc_int32_t>(cp.value)));
        i += cp.size;
    }
    return std::clamp(sum, 1, 2);
}

int text_width(std::string_view text) {
    int width = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t end = next_char(text, i);
        width += char_width(text.substr(i, end - i));
        i = end;
    }
    return width;
}

std::string shown(std::string_view cluster) {
    if (cluster.empty()) return {};
    const CodePoint first = decode(cluster, 0);
    if (!first.valid) return "\xEF\xBF\xBD";
    if (cluster == "\r\n") return "^M";
    if (first.value == '\t') return std::string(tab_width, ' ');
    if (first.value < 0x20 || first.value == 0x7F) return {'^', static_cast<char>(first.value ^ 0x40)};
    const auto kind = category(first.value);
    if (kind == UTF8PROC_CATEGORY_CC) return "\xEF\xBF\xBD";
    if (kind == UTF8PROC_CATEGORY_CF || kind == UTF8PROC_CATEGORY_ZL || kind == UTF8PROC_CATEGORY_ZP) {
        return first.value == 0xAD ? "-" : "\xE2\x99\xA6";      // ♦
    }
    std::string out;
    if (kind == UTF8PROC_CATEGORY_MN || kind == UTF8PROC_CATEGORY_ME) {
        append_utf8(out, 0x25CC);       // a mark without a letter is put on a dotted circle
    }
    // A control character inside a cluster must never reach the terminal.
    for (std::size_t i = 0; i < cluster.size();) {
        const CodePoint cp = decode(cluster, i);
        if (cp.value >= 0x20) out.append(cluster, i, cp.size);
        i += cp.size;
    }
    return out;
}

bool uncertain_width(std::string_view cluster) {
    if (cluster.empty()) return false;
    const CodePoint first = decode(cluster, 0);
    return !(first.size == cluster.size() && is_plain(first.value));
}

bool is_word(char32_t cp) {
    switch (category(cp)) {
        case UTF8PROC_CATEGORY_LU:
        case UTF8PROC_CATEGORY_LL:
        case UTF8PROC_CATEGORY_LT:
        case UTF8PROC_CATEGORY_LM:
        case UTF8PROC_CATEGORY_LO:
        case UTF8PROC_CATEGORY_ND:
        case UTF8PROC_CATEGORY_NL:
        case UTF8PROC_CATEGORY_NO: return true;
        default: return cp == '_';
    }
}

std::size_t word_left(std::string_view text, std::size_t pos) {
    const auto word_before = [&](std::size_t p) { return is_word(decode(text, prev_char(text, p)).value); };
    while (pos > 0 && !word_before(pos)) pos = prev_char(text, pos);
    while (pos > 0 && word_before(pos)) pos = prev_char(text, pos);
    return pos;
}

std::size_t word_right(std::string_view text, std::size_t pos) {
    while (pos < text.size() && is_word(decode(text, pos).value)) pos = next_char(text, pos);
    while (pos < text.size() && !is_word(decode(text, pos).value)) pos = next_char(text, pos);
    return pos;
}

char32_t to_latin(char32_t cp) {
    static constexpr std::u32string_view russian =
        U"ёйцукенгшщзхъфывапролджэячсмитьбю.ЁЙЦУКЕНГШЩЗХЪФЫВАПРОЛДЖЭЯЧСМИТЬБЮ,";
    static constexpr std::u32string_view latin =
        U"`qwertyuiop[]asdfghjkl;'zxcvbnm,./~QWERTYUIOP{}ASDFGHJKL:\"ZXCVBNM<>?";
    static_assert(russian.size() == latin.size());
    const std::size_t i = russian.find(cp);
    return i == std::u32string_view::npos ? cp : latin[i];
}

}  // namespace dorli
