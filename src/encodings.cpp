#include "encodings.h"

#include <algorithm>
#include <climits>
#include <iterator>

#include "unicode.h"

namespace dorli {

namespace {

struct CodePage {
    std::string_view name;
    std::string_view names;     // in spaces
    char16_t upper[128];        // 0: there is no such character
};

constexpr CodePage pages[] = {
#include "codepages.inc"
};

const CodePage* page(std::string_view name) {
    const auto* it = std::find_if(std::begin(pages), std::end(pages), [&](const CodePage& p) { return p.name == name; });
    return it == std::end(pages) ? nullptr : it;
}

unsigned byte_at(std::string_view s, std::size_t i) { return static_cast<unsigned char>(s[i]); }

// The length of the longest beginning of a sequence that could have gone on well, at least 1.
std::size_t broken_size(std::string_view s, std::size_t pos) {
    const unsigned first = byte_at(s, pos);
    const std::size_t n = utf8_length(static_cast<unsigned char>(first));
    std::size_t i = 1;
    for (; i < n && pos + i < s.size(); ++i) {
        const unsigned b = byte_at(s, pos + i);
        unsigned low = 0x80, high = 0xBF;
        if (i == 1 && first == 0xE0) low = 0xA0;
        if (i == 1 && first == 0xED) high = 0x9F;
        if (i == 1 && first == 0xF0) low = 0x90;
        if (i == 1 && first == 0xF4) high = 0x8F;
        if (b < low || b > high) break;
    }
    return i;
}

// Puts the wrong bytes from pos to end into the text.
void wrong(Text& out, std::string_view data, std::size_t pos, std::size_t end, OnError on_error) {
    if (on_error == OnError::fail) throw DecodeError();
    if (on_error == OnError::replace) {
        out += U'\uFFFD';
        return;
    }
    for (; pos < end; ++pos) {
        if (byte_at(data, pos) < 0x80) throw DecodeError();
        out += static_cast<char32_t>(0xDC00 + byte_at(data, pos));
    }
}

Text from_utf8_bytes(std::string_view data, OnError on_error) {
    Text out;
    out.reserve(data.size());
    for (std::size_t i = 0; i < data.size();) {
        if (byte_at(data, i) < 0x80) {
            out += static_cast<char32_t>(byte_at(data, i++));
            continue;
        }
        const CodePoint cp = decode(data, i);
        if (cp.valid) {
            out += cp.value;
            i += cp.size;
        } else {
            const std::size_t n = broken_size(data, i);
            wrong(out, data, i, i + n, on_error);
            i += n;
        }
    }
    return out;
}

Text from_utf16(std::string_view data, bool big, OnError on_error) {
    Text out;
    out.reserve(data.size() / 2);
    const auto unit = [&](std::size_t i) -> char32_t {
        return big ? byte_at(data, i) << 8 | byte_at(data, i + 1) : byte_at(data, i + 1) << 8 | byte_at(data, i);
    };
    std::size_t i = 0;
    while (i < data.size()) {
        if (i + 1 == data.size()) {
            wrong(out, data, i, i + 1, on_error);
            break;
        }
        const char32_t c = unit(i);
        if (c < 0xD800 || c >= 0xE000) {
            out += c;
            i += 2;
            continue;
        }
        if (c < 0xDC00 && i + 3 >= data.size()) {           // cut in the middle of a pair
            const std::size_t end = data.size();
            if (on_error == OnError::keep) {
                // a handler of Python takes as many wrong bytes as it can
                std::size_t n = 0;
                while (i + n < end && byte_at(data, i + n) >= 0x80) ++n;
                if (n == 0) throw DecodeError();
                wrong(out, data, i, i + n, on_error);
                i += n;
                continue;
            }
            wrong(out, data, i, end, on_error);
            break;
        }
        const char32_t next = c < 0xDC00 ? unit(i + 2) : 0;
        if (next >= 0xDC00 && next < 0xE000) {
            out += 0x10000 + ((c - 0xD800) << 10) + (next - 0xDC00);
            i += 4;
            continue;
        }
        if (on_error == OnError::keep) {
            if (byte_at(data, i) < 0x80) throw DecodeError();
            const std::size_t n = byte_at(data, i + 1) >= 0x80 ? 2 : 1;
            wrong(out, data, i, i + n, on_error);
            i += n;
            continue;
        }
        wrong(out, data, i, i + 2, on_error);
        i += 2;
    }
    return out;
}

Text from_page(std::string_view data, const CodePage& p, OnError on_error) {
    Text out;
    out.reserve(data.size());
    for (std::size_t i = 0; i < data.size(); ++i) {
        const unsigned b = byte_at(data, i);
        if (b < 0x80) {
            out += static_cast<char32_t>(b);
        } else if (p.upper[b - 0x80]) {
            out += static_cast<char32_t>(p.upper[b - 0x80]);
        } else {
            wrong(out, data, i, i + 1, on_error);
        }
    }
    return out;
}

constexpr TextView frequent = U"оеаинтсрвлкмдпуяыьгзбчйхжшюцщэфъё";
constexpr TextView accented = U"àâäáãåçéèêëíìîïñóòôöõúùûüýÿœæßÀÂÄÁÃÅÇÉÈÊËÍÌÎÏÑÓÒÔÖÕÚÙÛÜÝŸŒÆ";

bool has(TextView set, char32_t c) { return set.find(c) != set.npos; }

long long word_score(TextView w) {
    long long cyrillic = 0, latin = 0, score = 0;
    for (const char32_t c : w) {
        if (c >= 0x400 && c <= 0x4FF) ++cyrillic;
        if (c < 0x250 && is_alpha(c)) ++latin;
    }
    if (cyrillic && latin) return -6 * std::min(cyrillic, latin);
    for (const char32_t c : w) {
        if (latin) {
            if (has(accented, c)) {
                score += 2;
            } else if (c >= 0x80) {
                score -= 4;
            }
        } else if (c >= 0x80) {
            const char32_t low = lower(TextView(&c, 1))[0];
            score += has(frequent, low) ? (c == low ? 3 : 1) : -4;
        }
    }
    return score;
}

// How much the text looks like real text: Cyrillic letters in Cyrillic words, accented Latin letters in Latin
// words. Mixed alphabets in one word are bad.
long long text_score(TextView text) {
    long long score = 0;
    const auto letter = [](char32_t c) { return is_alnum(c) && !is_digit(c); };
    for (std::size_t i = 0; i < text.size();) {
        std::size_t end = i;
        bool only_ascii = true;
        for (; end < text.size() && letter(text[end]); ++end) only_ascii = only_ascii && text[end] < 0x80;
        if (!only_ascii) score += word_score(text.substr(i, end - i));
        i = end + 1;
    }
    for (const char32_t c : text) {
        if (c >= 0x80 && !is_alpha(c)) score += has(U"«»—–№“”„’‘…€", c) ? 1 : -4;
    }
    return score;
}

// Is it UTF-8 with a couple of broken bytes?
bool almost_utf8(std::string_view sample) {
    std::size_t good = 0, bad = 0;
    for (std::size_t i = 0; i < sample.size();) {
        const std::size_t n = utf8_length(static_cast<unsigned char>(sample[i]));
        std::size_t k = 1;
        while (k < n && i + k < sample.size() && (byte_at(sample, i + k) & 0xC0) == 0x80) ++k;
        if (n > 1 && k == n) {
            ++good;
            i += n;
        } else {
            ++i;
        }
    }
    for (const char32_t c : from_utf8_bytes(sample, OnError::keep)) bad += c >= 0xDC80 && c <= 0xDCFF;
    return good >= 8 && bad * 20 <= good;
}

}  // namespace

std::string codec_name(std::string_view name) {
    std::string n;
    for (const char c : name) {
        const auto low = static_cast<char>(ascii_lower(static_cast<unsigned char>(c)));
        if ((low >= 'a' && low <= 'z') || (low >= '0' && low <= '9')) {
            n += low;
        } else if (!n.empty() && n.back() != '_') {
            n += '_';
        }
    }
    while (!n.empty() && n.back() == '_') n.pop_back();
    static constexpr std::pair<std::string_view, std::string_view> own[] = {
        {"utf8", "utf-8"}, {"utf_8", "utf-8"}, {"u8", "utf-8"}, {"utf", "utf-8"}, {"cp65001", "utf-8"},
        {"utf_8_bom", "utf-8-sig"}, {"utf_8_sig", "utf-8-sig"}, {"utf16", "utf-16"}, {"utf_16", "utf-16"},
        {"utf_16le", "utf-16-le"}, {"utf_16_le", "utf-16-le"}, {"utf_16be", "utf-16-be"}, {"utf_16_be", "utf-16-be"},
        {"win1251", "cp1251"}, {"koi8", "koi8_r"}, {"dos", "cp866"}};
    for (const auto& [alias, codec] : own) {
        if (n == alias) return std::string(codec);
    }
    if (n.empty()) return {};
    for (const CodePage& p : pages) {
        if (p.names.find(" " + n + " ") != p.names.npos) return std::string(p.name);
    }
    return {};
}

Text decode_text(std::string_view data, std::string_view codec, OnError on_error) {
    if (codec == "utf-8") return from_utf8_bytes(data, on_error);
    if (codec == "utf-8-sig") return from_utf8_bytes(data.substr(data.starts_with("\xEF\xBB\xBF") ? 3 : 0), on_error);
    if (codec == "utf-16-le") return from_utf16(data, false, on_error);
    if (codec == "utf-16-be") return from_utf16(data, true, on_error);
    if (codec == "utf-16") {
        const bool big = data.starts_with("\xFE\xFF");
        return from_utf16(data.substr(big || data.starts_with("\xFF\xFE") ? 2 : 0), big, on_error);
    }
    const CodePage* p = page(codec);
    if (!p) throw DecodeError();
    return from_page(data, *p, on_error);
}

bool is_utf8(std::string_view data) {
    for (std::size_t i = 0; i < data.size();) {
        if (byte_at(data, i) < 0x80) {
            ++i;
            continue;
        }
        const CodePoint cp = decode(data, i);
        if (!cp.valid) return false;
        i += cp.size;
    }
    return true;
}

std::string detect_codec(std::string_view data) {
    if (data.starts_with("\xEF\xBB\xBF")) return "utf-8-sig";
    if (data.starts_with("\xFF\xFE") || data.starts_with("\xFE\xFF")) return "utf-16";
    if (is_utf8(data)) return "utf-8";
    const std::string_view sample = data.substr(0, 65536);
    if (almost_utf8(sample)) return "utf-8";
    std::string best = "latin_1";
    long long best_score = LLONG_MIN;
    for (const char* codec : {"cp1251", "koi8_r", "cp866", "cp1252"}) {
        try {
            const long long score = text_score(decode_text(sample, codec, OnError::fail));
            if (score > best_score) {
                best = codec;
                best_score = score;
            }
        } catch (const DecodeError&) {
        }
    }
    return best;
}

Decoded decode_file(std::string_view data, std::string codec) {
    if (codec.empty()) codec = detect_codec(data);
    try {
        return {decode_text(data, codec, OnError::keep), codec};
    } catch (const DecodeError&) {
        return {decode_text(data, codec, OnError::replace), codec};
    }
}

}  // namespace dorli
