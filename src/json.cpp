#include "json.h"

#include <charconv>

#include "unicode.h"

namespace dorli {

namespace {

bool is_stand_in(char32_t cp) { return cp >= 0x10D800 && cp < 0x10E000; }

// The number of \uXXXX at pos, or -1.
int escaped(std::string_view text, std::size_t pos) {
    if (pos + 6 > text.size() || text[pos] != '\\' || text[pos + 1] != 'u') return -1;
    int value = 0;
    const char* end = text.data() + pos + 6;
    const auto r = std::from_chars(text.data() + pos + 2, end, value, 16);
    return r.ec == std::errc() && r.ptr == end && value >= 0 ? value : -1;
}

// Integers that do not fit into 64 bits would turn into inexact ones.
struct Exact : nlohmann::json_sax<Json> {
    bool exact = true;
    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(number_integer_t) override { return true; }
    bool number_unsigned(number_unsigned_t) override { return true; }
    bool number_float(number_float_t, const string_t& s) override {
        if (s.find_first_of(".eE") == string_t::npos) exact = false;
        return true;
    }
    bool string(string_t&) override { return true; }
    bool binary(binary_t&) override { return true; }
    bool start_object(std::size_t) override { return true; }
    bool key(string_t&) override { return true; }
    bool end_object() override { return true; }
    bool start_array(std::size_t) override { return true; }
    bool end_array() override { return true; }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }
};

}  // namespace

std::optional<Json> parse_json(std::string_view text) {
    std::string ready;
    ready.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '\\') {
            const int code = escaped(text, i);
            if (code < 0) {                                 // \n, \\ and the like
                ready.append(text, i, 2);
                i += 2;
                continue;
            }
            const int next = escaped(text, i + 6);
            if (code >= 0xD800 && code < 0xDC00 && next >= 0xDC00 && next < 0xE000) {
                if (code == 0xDBF6 || code == 0xDBF7) return std::nullopt;      // our own stand-ins, see below
                ready.append(text, i, 12);
                i += 12;
                continue;
            }
            if (code >= 0xD800 && code < 0xE000) {
                append_utf8(ready, surrogate_shift + static_cast<char32_t>(code));
            } else {
                ready.append(text, i, 6);
            }
            i += 6;
            continue;
        }
        if (static_cast<unsigned char>(text[i]) == 0xF4 && is_stand_in(decode(text, i).value)) return std::nullopt;
        ready += text[i++];
    }
    Exact check;
    if (!Json::sax_parse(ready, &check) || !check.exact) return std::nullopt;
    Json value = Json::parse(ready, nullptr, false);
    if (value.is_discarded()) return std::nullopt;
    return value;
}

std::string dump_json(const Json& value) {
    const std::string text = value.dump(1, ' ', false, Json::error_handler_t::replace);
    if (text.find('\xF4') == std::string::npos) return text;
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const CodePoint cp = decode(text, i);
        if (is_stand_in(cp.value)) {
            static constexpr char digits[] = "0123456789abcdef";
            const auto code = static_cast<unsigned>(cp.value - surrogate_shift);
            out += "\\u";
            for (const int shift : {12, 8, 4, 0}) out += digits[(code >> shift) & 15];
        } else {
            out.append(text, i, cp.size);
        }
        i += cp.size;
    }
    return out;
}

}  // namespace dorli
