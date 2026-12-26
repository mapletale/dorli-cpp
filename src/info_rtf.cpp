// Facts from the {\info ...} group of RTF.
#include <algorithm>

#include "encodings.h"
#include "info.h"
#include "parsing.h"
#include "regex.h"

namespace dorli {

using namespace parsing;

namespace {

Text latin(std::string_view bytes) {
    Text out;
    for (const char c : bytes) out += static_cast<unsigned char>(c);
    return out;
}

// "\u-10179?\u-8704?" is one character outside of the first 65536.
Text joined_pairs(TextView text) {
    Text out;
    for (const char32_t c : text) {
        if (c >= 0xDC00 && c < 0xE000 && !out.empty() && out.back() >= 0xD800 && out.back() < 0xDC00) {
            out.back() = 0x10000 + ((out.back() - 0xD800) << 10) + (c - 0xDC00);
        } else {
            out += c;
        }
    }
    for (char32_t& c : out) {
        if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
    }
    return out;
}

}  // namespace

void read_rtf(std::string_view data, Info& info) {
    static const Regex page("\\\\ansicpg([0-9]+)");
    static const Regex code("\\\\u(-?)([0-9]+) ?(?:\\\\'[0-9a-fA-F]{2}|\\?)?");
    static const Regex bytes("(?:\\\\'[0-9a-fA-F]{2})+");
    static const Regex escaped("\\\\([\\\\{}])");
    static const Regex people("[;&]");
    const std::size_t start = data.find("{\\info");       // after the tables of fonts and styles, which can be long
    const Text head = latin(data.substr(start == data.npos ? 0 : start, 65536)), top = latin(data.substr(0, 4096));
    std::string codec = "cp1252";
    if (const auto m = page.search(top)) codec = codec_name("cp" + to_utf8((*m)[1]));
    const auto get = [&](const std::string& word) {
        const auto found = Regex("\\{\\\\" + word + " ((?:[^{}\\\\]++|\\\\.)*+)\\}", "s").search(head);
        if (!found) return Text();
        Text text = code.replace((*found)[1], [](const Match& m) {
            char32_t n = 0;
            for (const char32_t c : m[2]) n = (n * 10 + (c - U'0')) % 0x10000;
            return Text(1, m[1].empty() ? n : (0x10000 - n) % 0x10000);
        });
        if (codec.empty() && bytes.test(text)) return Text();       // an encoding that is not known: the name of the file is better
        text = bytes.replace(text, [&](const Match& m) {
            std::string raw;
            for (std::size_t i = 0; i < m[0].size(); i += 4) raw += static_cast<char>(std::stoi(to_utf8(m[0].substr(i + 2, 2)), nullptr, 16));
            return decode_text(raw, codec, OnError::replace);
        });
        return clean(joined_pairs(escaped.replace(text, [](const Match& m) { return Text(m[1]); })));
    };
    info.title = get("title");
    info.annotation = get("subject");
    info.authors = people.split(get("author"));
}

}  // namespace dorli
