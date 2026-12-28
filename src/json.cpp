#include "json.h"

#include <charconv>
#include <unordered_map>
#include <vector>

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

// Makes the value in one pass. The parser of the library looks for every new key among all the others, and an object may
// have a key for each book of a large library.
struct Builder final : nlohmann::json_sax<Json> {
    Json value;

    bool null() override { return put(nullptr); }
    bool boolean(bool b) override { return put(b); }
    bool number_integer(number_integer_t n) override { return put(n); }
    bool number_unsigned(number_unsigned_t n) override { return put(n); }
    // Integers that do not fit into 64 bits would turn into inexact ones.
    bool number_float(number_float_t n, const string_t& s) override { return s.find_first_of(".eE") != string_t::npos && put(n); }
    bool string(string_t& s) override { return put(std::move(s)); }
    bool binary(binary_t&) override { return false; }
    bool start_object(std::size_t) override { return open(Json::object()); }
    bool key(string_t& s) override {
        key_ = std::move(s);
        return true;
    }
    bool end_object() override {
        drop_repeated(open_.back()->get_ref<Json::object_t&>());
        open_.pop_back();
        return true;
    }
    bool start_array(std::size_t) override { return open(Json::array()); }
    bool end_array() override {
        open_.pop_back();
        return true;
    }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }

private:
    bool put(Json v) {
        if (open_.empty()) {
            value = std::move(v);
        } else if (open_.back()->is_array()) {
            open_.back()->push_back(std::move(v));
        } else {
            append_key(*open_.back(), std::move(key_), std::move(v));
        }
        return true;
    }
    bool open(Json v) {
        put(std::move(v));
        // Nothing is added beside an open value, so the address holds.
        open_.push_back(open_.empty() ? &value : open_.back()->is_array() ? &open_.back()->back() : &open_.back()->get_ref<Json::object_t&>().back().second);
        return true;
    }
    // Of the values of one key the last one counts, in the place of the first.
    static void drop_repeated(Json::object_t& object) {
        std::unordered_map<std::string_view, Json*> places;
        bool repeated = false;
        for (auto& [name, v] : object) {
            const auto [place, fresh] = places.try_emplace(name, &v);
            if (fresh) continue;
            *place->second = std::move(v);
            repeated = true;
        }
        if (!repeated) return;
        Json::object_t once;
        for (auto& [name, v] : object) {
            if (places.at(name) == &v) once.Container::emplace_back(name, std::move(v));
        }
        object = std::move(once);
    }

    std::vector<Json*> open_;
    std::string key_;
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
    Builder made;
    if (!Json::sax_parse(ready, &made)) return std::nullopt;
    return std::move(made.value);
}

void append_key(Json& object, std::string key, Json value) {
    object.get_ref<Json::object_t&>().Container::emplace_back(std::move(key), std::move(value));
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
