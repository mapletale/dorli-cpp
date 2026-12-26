// Facts from MOBI and AZW3: a database of Palm OS whose first record describes the book.
#include <cstdint>
#include <map>
#include <stdexcept>

#include "books.h"
#include "encodings.h"
#include "info.h"
#include "parsing.h"
#include "regex.h"

namespace dorli {

using namespace parsing;

namespace {

std::uint32_t number(std::string_view data, std::size_t at, std::size_t size = 4) {
    if (at > data.size() || data.size() - at < size) throw std::out_of_range("the end is missing");
    std::uint32_t out = 0;
    for (const char c : data.substr(at, size)) out = out << 8 | static_cast<unsigned char>(c);
    return out;
}

std::string_view part(std::string_view data, std::size_t at, std::size_t size) {
    return at < data.size() ? data.substr(at, size) : std::string_view();
}

struct Palm {
    std::vector<std::size_t> starts;        // of the records, and the end of the file
    std::string_view first;                 // record
    bool mobi = false;                      // not only an old Palm text
    std::map<std::uint32_t, std::vector<std::string_view>> facts;      // EXTH, by their type

    explicit Palm(std::string_view data) {
        if (part(data, 60, 8) != "BOOKMOBI") throw BookError("the contents do not match the file type");
        const std::size_t count = number(data, 76, 2);
        for (std::size_t i = 0; i < count; ++i) {
            starts.push_back(number(data, 78 + 8 * i));
            if (starts.back() > data.size()) throw std::out_of_range("the end is missing");
        }
        starts.push_back(data.size());
        first = record(data, 0);
        mobi = part(first, 16, 4) == "MOBI";
        if (!mobi || !(number(first, 128) & 0x40)) return;
        std::size_t at = 16 + std::size_t{number(first, 20)};
        if (part(first, at, 4) != "EXTH") return;
        const std::uint32_t facts_count = number(first, at + 8);
        at += 12;
        for (std::uint32_t i = 0; i < facts_count; ++i) {
            const std::uint32_t kind = number(first, at), size = number(first, at + 4);
            if (size < 8) break;
            facts[kind].push_back(part(first, at + 8, size - 8));
            at += size;
        }
    }

    std::string_view record(std::string_view data, std::size_t i) const {
        const std::size_t from = starts.at(i), to = starts.at(i + 1);
        return from < to ? data.substr(from, to - from) : std::string_view();
    }
};

// "Simmons, Dan" -> "Dan Simmons"
Text name_first(const Text& name) {
    const std::size_t comma = name.find(U", ");
    if (comma == name.npos || name.find(U", ", comma + 2) != name.npos) return name;
    return name.substr(comma + 2) + U" " + name.substr(0, comma);
}

}  // namespace

void read_mobi(std::string_view data, Info& info) {
    static const Regex people("[;&]"), subjects("[;,]");
    const Palm palm(data);
    const std::string codec = palm.mobi && number(palm.first, 28) == 65001 ? "utf-8" : "cp1252";
    const auto all = [&](std::uint32_t kind) {
        std::vector<Text> out;
        const auto it = palm.facts.find(kind);
        if (it == palm.facts.end()) return out;
        for (const std::string_view v : it->second) {
            out.emplace_back(strip(unescape_html(decode_text(v, codec, OnError::replace))));
        }
        return out;
    };
    const auto first = [&](std::uint32_t kind) {
        const std::vector<Text> found = all(kind);
        return found.empty() ? Text() : found.front();
    };
    info.title = first(503);
    if (info.title.empty() && palm.mobi) {
        const std::uint32_t at = number(palm.first, 84), size = number(palm.first, 88);
        info.title = decode_text(part(palm.first, at, size), codec, OnError::replace);
    }
    for (const Text& v : all(100)) {
        for (const Text& a : people.split(v)) info.authors.push_back(name_first(Text(strip(a))));
    }
    for (const Text& v : all(105)) {
        for (const Text& g : subjects.split(v)) info.genres.emplace_back(strip(g));
    }
    info.publisher = first(101);
    info.annotation = first(103);
    info.isbn = first(104);
    info.year = year_of(first(106));
    info.lang = first(524);
    info.drm = number(palm.first, 12, 2) != 0;
}

std::string mobi_cover(std::string_view data) {
    const Palm palm(data);
    const auto cover = palm.facts.find(201);
    if (cover == palm.facts.end() || cover->second.front().size() != 4) return {};
    return std::string(palm.record(data, std::size_t{number(palm.first, 108)} + number(cover->second.front(), 0)));
}

}  // namespace dorli
