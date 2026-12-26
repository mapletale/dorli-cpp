// Facts from PDF: the XMP packet and the Info dictionary, found without reading the whole structure of the file.
#include <zlib.h>

#include <algorithm>
#include <optional>
#include <stdexcept>

#include "books.h"
#include "encodings.h"
#include "info.h"
#include "parsing.h"
#include "regex.h"

namespace dorli {

using namespace parsing;

namespace {

constexpr auto npos = std::string_view::npos;

bool is_gap(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
bool is_number(char c) { return c >= '0' && c <= '9'; }

// Moves over at least `least` characters of a kind. Returns false if there are fewer.
template <typename Kind>
bool skip(std::string_view data, std::size_t& at, Kind kind, std::size_t least) {
    const std::size_t from = at;
    while (at < data.size() && kind(data[at])) ++at;
    return at - from >= least;
}

bool skip_text(std::string_view data, std::size_t& at, std::string_view text) {
    if (data.substr(std::min(at, data.size()), text.size()) != text) return false;
    at += text.size();
    return true;
}

// "/Info 12 0 R" -> "12"; the last one in the file counts.
std::string_view info_reference(std::string_view data) {
    static constexpr std::string_view key = "/Info";
    for (std::size_t found = data.rfind(key); found != npos; found = found ? data.rfind(key, found - 1) : npos) {
        std::size_t at = found + key.size();
        if (!skip(data, at, is_gap, 1)) continue;
        const std::size_t from = at;
        if (!skip(data, at, is_number, 1)) continue;
        const std::string_view number = data.substr(from, at - from);
        if (skip(data, at, is_gap, 1) && skip(data, at, is_number, 1) && skip(data, at, is_gap, 1) && skip_text(data, at, "R")) {
            return number;
        }
    }
    return {};
}

// The contents of a stream; nothing if it is damaged. Not more than a list of small objects can need.
std::optional<std::string> inflated(std::string_view data) {
    constexpr std::size_t limit = std::size_t{1} << 24, step = std::size_t{1} << 16;
    z_stream z{};
    if (inflateInit(&z) != Z_OK) return std::nullopt;
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    z.avail_in = static_cast<uInt>(std::min<std::size_t>(data.size(), std::size_t{1} << 30));
    std::string out;
    int state = Z_OK;
    while (state == Z_OK && out.size() < limit) {
        const std::size_t old = out.size();
        out.resize(old + step);
        z.next_out = reinterpret_cast<Bytef*>(out.data() + old);
        z.avail_out = static_cast<uInt>(step);
        state = inflate(&z, Z_NO_FLUSH);
        out.resize(old + step - z.avail_out);
    }
    inflateEnd(&z);
    if (state != Z_OK && state != Z_STREAM_END && state != Z_BUF_ERROR) return std::nullopt;
    return out;
}

// The start and the end of "<<...key...>>" when only `room` characters without zeros are before the key and after it,
// and a stream follows.
struct StreamHead {
    std::string_view dictionary;
    std::size_t data;               // where the stream starts
};
std::optional<StreamHead> stream_at(std::string_view data, std::size_t start) {
    static constexpr std::string_view key = "/ObjStm";
    constexpr std::size_t room = 400;
    const std::size_t from = start + 2;
    const auto piece = [&](std::size_t at, std::size_t extra) {        // up to the first zero
        const std::string_view p = data.substr(std::min(at, data.size()), room + extra);
        return p.substr(0, p.find('\0'));
    };
    const std::string_view before = piece(from, key.size());
    for (std::size_t k = before.find(key); k != npos; k = before.find(key, k + 1)) {
        const std::size_t after = from + k + key.size();
        const std::string_view rest = piece(after, 2);
        for (std::size_t close = rest.find(">>"); close != npos; close = rest.find(">>", close + 1)) {
            std::size_t at = after + close + 2;
            skip(data, at, is_gap, 0);
            if (!skip_text(data, at, "stream")) continue;
            skip_text(data, at, "\r");
            if (skip_text(data, at, "\n")) return StreamHead{data.substr(from, after + close - from), at};
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> number_of(std::string_view text) {
    if (text.empty() || text.size() > 12 || !std::all_of(text.begin(), text.end(), is_number)) return std::nullopt;
    std::size_t n = 0;
    for (const char c : text) n = n * 10 + static_cast<std::size_t>(c - '0');
    return n;
}

// "/N 12" -> 12
std::optional<std::size_t> value_of(std::string_view dictionary, std::string_view key) {
    for (std::size_t found = dictionary.find(key); found != npos; found = dictionary.find(key, found + 1)) {
        std::size_t at = found + key.size();
        if (!skip(dictionary, at, is_gap, 1)) continue;
        const std::size_t from = at;
        if (skip(dictionary, at, is_number, 1)) return number_of(dictionary.substr(from, at - from));
    }
    return std::nullopt;
}

std::vector<std::string_view> words(std::string_view text) {
    std::vector<std::string_view> out;
    for (std::size_t at = 0; at < text.size();) {
        skip(text, at, is_gap, 0);
        const std::size_t from = at;
        if (skip(text, at, [](char c) { return !is_gap(c); }, 1)) out.push_back(text.substr(from, at - from));
    }
    return out;
}

// The source of an object; the last one with this number counts, as it does when a file was changed by adding to it.
std::string object(std::string_view data, std::string_view number) {
    constexpr std::size_t longest = 20000;
    std::optional<std::string_view> best;
    for (std::size_t found = data.find(number); found != npos;) {
        std::size_t at = found + number.size(), next = found + 1;
        const bool whole = found == 0 || !is_number(data[found - 1]);
        if (whole && skip(data, at, is_gap, 1) && skip(data, at, is_number, 1) && skip(data, at, is_gap, 1) && skip_text(data, at, "obj")) {
            const bool ends = at == data.size() || !(is_number(data[at]) || (data[at] >= 'A' && data[at] <= 'Z') ||
                                                    (data[at] >= 'a' && data[at] <= 'z') || data[at] == '_');
            const std::size_t end = ends ? data.substr(at, longest + 6).find("endobj") : npos;
            if (end != npos) {
                best = data.substr(at, end);
                next = at + end + 6;
            }
        }
        found = data.find(number, next);
    }
    if (best) return std::string(*best);
    // Newer files keep small objects in compressed streams.
    for (std::size_t found = data.find("<<"); found != npos;) {
        const std::optional<StreamHead> head = stream_at(data, found);
        found = data.find("<<", head ? head->data : found + 1);
        if (!head) continue;
        const auto count = value_of(head->dictionary, "/N"), first = value_of(head->dictionary, "/First");
        if (!count || !first) continue;
        const std::optional<std::string> text = inflated(data.substr(head->data));
        if (!text) continue;
        const std::vector<std::string_view> table = words(std::string_view(*text).substr(0, *first));
        for (std::size_t i = 0; i + 1 < table.size(); i += 2) {
            if (table[i] != number) continue;
            const auto from = number_of(table[i + 1]);
            const auto to = i + 3 < table.size() ? number_of(table[i + 3]) : std::optional(text->size());
            if (!from || !to || *from + *first > text->size()) break;
            const std::size_t start = *from + *first, end = i + 3 < table.size() ? *to + *first : text->size();
            return end > start ? text->substr(start, end - start) : std::string();
        }
    }
    return {};
}

// The end of "(text)" that starts at `at`; brackets inside may be nested once.
std::size_t end_of_string(std::string_view s, std::size_t at, int depth = 0) {
    for (++at; at < s.size(); ++at) {
        if (s[at] == ')') return at;
        if (s[at] == '\\') {
            ++at;
        } else if (s[at] == '(') {
            if (depth || (at = end_of_string(s, at, 1)) == npos) return npos;
        }
    }
    return npos;
}

std::string without_escapes(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 == s.size()) {
            out += s[i];
            continue;
        }
        const char c = s[++i];
        if (c >= '0' && c <= '7') {
            int code = 0;
            std::size_t n = 0;
            for (; n < 3 && i + n < s.size() && s[i + n] >= '0' && s[i + n] <= '7'; ++n) code = code * 8 + (s[i + n] - '0');
            out += static_cast<char>(code & 0xFF);
            i += n - 1;
        } else if (c == '\r') {                 // the line goes on
            if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
        } else if (c == 'n' || c == 'r' || c == 't') {
            out += c == 'n' ? '\n' : c == 'r' ? '\r' : '\t';
        } else if (c != '\n' && c != 'b' && c != 'f') {
            out += c;
        }
    }
    return out;
}

Text decoded(std::string_view raw) {
    if (raw.starts_with("\xFE\xFF") || raw.starts_with("\xFF\xFE")) return decode_text(raw, "utf-16", OnError::replace);
    if (raw.starts_with("\xEF\xBB\xBF")) return decode_text(raw.substr(3), "utf-8", OnError::replace);
    Text out;
    for (const char c : raw) out += static_cast<unsigned char>(c);
    return out;
}

// The value of a key: (text) or <hex>.
Text string_of(std::string_view dictionary, std::string_view key) {
    static constexpr std::string_view digits = "0123456789abcdef";
    for (std::size_t found = dictionary.find(key); found != npos; found = dictionary.find(key, found + 1)) {
        std::size_t at = found + key.size();
        skip(dictionary, at, is_gap, 0);
        if (at == dictionary.size()) break;
        if (dictionary[at] == '(') {
            const std::size_t end = end_of_string(dictionary, at);
            if (end != npos) return decoded(without_escapes(dictionary.substr(at + 1, end - at - 1)));
        } else if (dictionary[at] == '<') {
            std::string raw;
            bool half = false;
            for (++at; at < dictionary.size(); ++at) {
                if (is_gap(dictionary[at])) continue;
                const std::size_t digit = digits.find(static_cast<char>(ascii_lower(static_cast<unsigned char>(dictionary[at]))));
                if (digit == npos) break;
                if (half) {
                    raw.back() = static_cast<char>(static_cast<unsigned char>(raw.back()) | digit);
                } else {
                    raw += static_cast<char>(digit << 4);
                }
                half = !half;
            }
            if (at < dictionary.size() && dictionary[at] == '>') return decoded(raw);
        }
    }
    return {};
}

void read_xmp(Element& root, Info& info) {
    const auto items = [](Element& e) {
        std::vector<Text> out;
        for (const Element* li : all_elements(e)) {
            if (li->name() == U"li") out.push_back(clean(li->text));
        }
        std::erase_if(out, [](const Text& t) { return t.empty(); });
        if (out.empty()) out.push_back(clean(inner_text(e)));
        return out;
    };
    const auto fill = [](Text& field, const Text& value) {
        if (field.empty()) field = value;
    };
    for (Element* e : all_elements(root)) {
        const TextView tag = e->name();
        const bool list = tag == U"creator" || tag == U"subject";
        Text* field = tag == U"title"         ? &info.title
                      : tag == U"publisher"   ? &info.publisher
                      : tag == U"isbn"        ? &info.isbn
                      : tag == U"description" ? &info.annotation
                      : tag == U"language"    ? &info.lang
                                              : nullptr;
        if (!list && !field && tag != U"date" && tag != U"series" && tag != U"series_index") continue;
        const std::vector<Text> found = items(*e);
        if (found.front().empty()) continue;
        if (field) {
            fill(*field, found.front());
        } else if (list) {
            std::vector<Text>& names = tag == U"creator" ? info.authors : info.genres;
            if (names.empty()) names = found;
        } else if (tag == U"date") {
            fill(info.year, year_of(found.front()));
        } else if (tag == U"series_index") {
            info.number = whole(found.front());
        } else {
            for (const Element* v : all_elements(*e)) {
                if (v->name() != U"value") continue;
                if (const Text name = clean(v->text); !name.empty()) info.series = name;
                break;
            }
        }
    }
}

}  // namespace

void read_pdf(std::string_view data, Info& info) {
    static constexpr std::string_view xmp = "<x:xmpmeta", xmp_end = "</x:xmpmeta>";
    static const Regex people("[;&]"), subjects("[;,]");
    static const Regex source_name("^microsoft (?:word|powerpoint)|\\.(?:docx?|indd|qxd|pdf|tex|dvi|rtf)$", "i");
    if (data.substr(0, 1024).find("%PDF-") == npos) throw BookError("the contents do not match the file type");
    if (const std::size_t start = data.rfind(xmp); start != npos) {
        const std::size_t end = data.find(xmp_end, start);
        if (end != npos) {
            try {
                const Xml packet(data.substr(start, end + xmp_end.size() - start));
                read_xmp(packet.root(), info);
            } catch (const XmlError&) {         // there is the dictionary too
            }
        }
    }
    const std::string_view reference = info_reference(data);
    if (!reference.empty() && data.find("/Encrypt") == npos) {
        const std::string dictionary = object(data, reference);
        if (info.title.empty()) info.title = clean(string_of(dictionary, "/Title"));
        if (info.authors.empty()) info.authors = people.split(string_of(dictionary, "/Author"));
        if (info.annotation.empty()) info.annotation = clean(string_of(dictionary, "/Subject"));
        if (info.genres.empty()) info.genres = subjects.split(string_of(dictionary, "/Keywords"));
    }
    // The name of the source file is not a title.
    if (source_name.test(info.title)) info.title.clear();
}

}  // namespace dorli
