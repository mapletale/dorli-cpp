// libFuzzer: whatever is in a file, the program must not crash, hang or give a book that breaks its own rules.
// The first byte tells the format, the rest is the file.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>

#include "bookinfo.h"
#include "books.h"
#include "unicode.h"

namespace {

void require(bool good, const char* what) {
    if (good) return;
    std::fprintf(stderr, "broken rule: %s\n", what);
    std::abort();
}

int length(const std::string& text) {
    int n = 0;
    for (std::size_t i = 0; i < text.size(); ++n) i += dorli::decode(text, i).size;
    return n;
}

bool is_break(const dorli::Block& b) { return b.kind == dorli::Kind::gap || b.kind == dorli::Kind::separator; }

void check(const dorli::Book& book) {
    bool any = false;
    for (const auto& ch : book.chapters) {
        require(dorli::valid_utf8(ch.title) == ch.title, "a title is UTF-8");
        for (std::size_t i = 0; i < ch.blocks.size(); ++i) {
            const auto& b = ch.blocks[i];
            any = true;
            require(dorli::valid_utf8(b.text) == b.text, "a paragraph is UTF-8");
            require(!is_break(b) || b.text.empty(), "a break has no text");
            require(!is_break(b) || (i > 0 && i + 1 < ch.blocks.size()), "no break at the edge of a chapter");
        }
    }
    require(any, "a book has a text");
    const auto text = [&](int chapter, int block) -> const std::string& {
        const auto& ch = book.chapters.at(static_cast<std::size_t>(chapter));
        return block < 0 ? ch.title : ch.blocks.at(static_cast<std::size_t>(block)).text;
    };
    for (const auto& [from, links] : book.links) {
        const int size = length(text(from.first, from.second));
        for (const auto& l : links) {
            require(l.start >= 0 && l.start < l.end && l.end <= size, "a link is inside its paragraph");
            if (!l.address.empty()) continue;
            require(l.place.start >= 0 && l.place.start <= length(text(l.place.chapter, l.place.block)), "a link leads into the book");
            require(!dorli::note_text(book, l.place).empty(), "a note has a text");
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    static constexpr const char* names[] = {"a.fb2", "a.html", "a.epub", "a.docx", "a.odt", "a.txt", "a.md", "a.fb2.zip",
                                             "a.mobi", "a.pdf", "a.rtf"};
    if (size == 0) return 0;
    const std::string name = names[data[0] % std::size(names)];
    const std::string_view file(reinterpret_cast<const char*>(data) + 1, size - 1);
    try {
        check(dorli::load_book(name, file));
    } catch (const dorli::BookError&) {
    }
    try {
        dorli::BookInfo info = dorli::read_info(name, file);
        require(info.authors.size() == info.sort.size(), "every author has a key to sort by");
        dorli::add_sidecar(file, info);
    } catch (const dorli::BookError&) {
    }
    dorli::read_cover(name, file);
    return 0;
}
