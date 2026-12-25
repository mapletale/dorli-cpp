// For tests/compare/notes.py: finds the places of notes, as Dornix Library does.
//
// Reads lines of JSON: {"before": book, "after": book, "ranges": [[chapter, block, start, end]]}, where a book is
// [[title, [paragraph]]]. Makes the anchors in the first book, looks for them in the second one and prints both, with
// the words of the paragraphs.
#include <iostream>

#include "notes.h"

using namespace dorli;

namespace {

Book book_of(const Json& data) {
    Book out;
    for (const Json& chapter : data) {
        out.chapters.push_back({chapter[0], {}});
        for (const Json& text : chapter[1]) out.chapters.back().blocks.push_back({Kind::paragraph, text});
    }
    return out;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    for (std::string line; std::getline(std::cin, line);) {
        const Json task = Json::parse(line);
        const Book a = book_of(task["before"]), b = book_of(task["after"]);
        const BookText before(a), after(b);
        Json anchors = Json::array(), places = Json::array(), words = Json::array();
        for (const Json& r : task["ranges"]) {
            const Json anchor = make_anchor(before, {r[0], r[1], r[2]}, r[3]);
            const auto place = find_place(after, anchor);
            const auto range = find_range(after, anchor);
            anchors.push_back(anchor);
            places.push_back({place ? Json{place->chapter, place->block, place->start} : Json(),
                              range ? Json{range->chapter, range->block, range->start, range->end} : Json()});
        }
        for (const BookText::Part& p : before.parts()) {
            for (const auto& [from, to] : words_of(p.text)) {
                const auto [x, y] = core_of(p.text, from, to);
                words.push_back({from, to, x, y});
            }
        }
        std::cout << Json{{"anchors", anchors}, {"places", places}, {"words", words}}.dump() << "\n";
    }
}
