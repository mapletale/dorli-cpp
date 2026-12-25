// What the program has read from book files, as JSON lines. The comparison with Dornix Library works with it.
//
//     book_dump            reads requests from the standard input: the name of the book, a tab, the path of the file
#include <iostream>

#include "bookinfo.h"
#include "books.h"
#include "json.h"

namespace {

using dorli::Json;

Json book_of(const std::string& name, const std::string& data) {
    try {
        const dorli::Book book = dorli::load_book(name, data);
        Json out = {{"title", book.title}, {"author", book.author}, {"fmt", book.format}, {"damaged", book.damaged}};
        Json& chapters = out["chapters"] = Json::array();
        for (const auto& ch : book.chapters) {
            Json blocks = Json::array();
            for (const auto& b : ch.blocks) blocks.push_back({dorli::kind_name(b.kind), b.text});
            chapters.push_back({ch.title, std::move(blocks)});
        }
        Json& links = out["links"] = Json::array();
        for (const auto& [from, found] : book.links) {
            for (const auto& l : found) {
                Json where = l.address.empty() ? Json{l.place.chapter, l.place.block, l.place.start} : Json(l.address);
                Json note = l.address.empty() ? Json(dorli::note_text(book, l.place)) : Json();
                links.push_back({from.first, from.second, l.start, l.end, std::move(where), std::move(note)});
            }
        }
        return out;
    } catch (const dorli::BookError& e) {
        return {{"error", e.what()}};
    }
}

Json info_of(const std::string& name, const std::string& data) {
    try {
        const dorli::BookInfo i = dorli::read_info(name, data);
        return {{"title", i.title},         {"authors", i.authors}, {"sort", i.sort},     {"series", i.series},
                {"number", i.number},       {"year", i.year},       {"lang", i.lang},     {"publisher", i.publisher},
                {"isbn", i.isbn},           {"genres", i.genres},   {"tags", i.tags},     {"annotation", i.annotation},
                {"rating", i.rating},       {"format", i.format},   {"drm", i.drm}};
    } catch (const dorli::BookError& e) {
        return {{"error", e.what()}};
    }
}

Json cover_of(const std::string& name, const std::string& data) {
    const auto cover = dorli::read_cover(name, data);
    return cover ? Json{cover->extension, cover->data.size()} : Json();
}

}  // namespace

int main() {
    for (std::string line; std::getline(std::cin, line);) {
        const std::size_t tab = line.find('\t');
        const std::string name = line.substr(0, tab), path = line.substr(tab + 1);
        const std::string data = dorli::read_file(dorli::path_of(path));
        const Json out = {{"book", book_of(name, data)}, {"info", info_of(name, data)}, {"cover", cover_of(name, data)}};
        std::cout << out.dump(-1, ' ', true, Json::error_handler_t::replace) << std::endl;
    }
}
