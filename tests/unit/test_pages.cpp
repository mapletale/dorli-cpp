#include <catch2/catch_test_macros.hpp>
#include <random>

#include "pages.h"

using namespace dorli;

namespace {

std::string shown(const PageLine& line) {
    std::string out;
    int x = 0;
    for (const auto& w : line.words()) {
        out += std::string(static_cast<std::size_t>(std::max(0, w.x - x)), ' ') + to_utf8(w.text);
        x = w.x + columns_of(w.text);
    }
    return out;
}

std::vector<std::string> wrapped_at(const std::string& text, int first, int rest) {
    const Text t = from_utf8(text);
    std::vector<std::string> out;
    for (const auto& [a, b] : wrap_lines(t, first, rest)) {
        out.push_back(to_utf8(TextView(t).substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a))));
    }
    return out;
}

Book random_book(std::mt19937& random) {
    static const std::vector<std::string> words = {"Мы", "стояли", "в", "местечке", "the", "fox", "你好世界", "e\u0301te\u0301", "5\u00a0км",
                                                   "👩‍👩‍👧‍👦", "а—б", "🇷🇺", "очень-длинное-слово-которое-никуда-не-помещается", "…"};
    const auto pick = [&](std::size_t n) { return static_cast<std::size_t>(random()) % n; };
    Book book;
    book.title = "Книга";
    book.author = pick(2) ? "Автор" : "";
    const std::size_t chapters = pick(5);
    for (std::size_t c = 0; c < chapters; ++c) {
        Chapter chapter;
        if (pick(3)) chapter.title = "Глава " + words[pick(words.size())];
        const std::size_t blocks = pick(12);
        for (std::size_t b = 0; b < blocks; ++b) {
            const Kind kind = static_cast<Kind>(pick(7));
            std::string text;
            if (kind != Kind::gap && kind != Kind::separator) {
                for (std::size_t n = pick(40); n-- > 0;) text += words[pick(words.size())] + (pick(9) ? " " : "  ");
            }
            chapter.blocks.push_back({kind, text});
        }
        book.chapters.push_back(chapter);
    }
    return book;
}

}  // namespace

TEST_CASE("lines are broken between words") {
    using Lines = std::vector<std::string>;
    CHECK(wrapped_at("one two three", 7, 7) == Lines{"one two", "three"});
    CHECK(wrapped_at("  one   two  ", 20, 20) == Lines{"one   two"});
    CHECK(wrapped_at("abcdefgh ij", 3, 4) == Lines{"abc", "defg", "h ij"});
    CHECK(wrapped_at("", 5, 5).empty());
    CHECK(wrapped_at("你好世界", 5, 5) == Lines{"你好", "世界"});
    CHECK(wrapped_at("e\u0301e\u0301e\u0301", 2, 2) == Lines{"e\u0301e\u0301", "e\u0301"});       // a letter keeps its accent
    CHECK(wrapped_at("ab 5\u00a0км", 6, 6) == Lines{"ab", "5\u00a0км"});                             // a number keeps its unit
    CHECK(wrapped_at("👩‍👩‍👧‍👦👩‍👩‍👧‍👦", 1, 1) == Lines{"👩‍👩‍👧‍👦", "👩‍👩‍👧‍👦"});
}

TEST_CASE("a justified line reaches the edge") {
    Book book;
    book.chapters.push_back({"", {{Kind::paragraph, "aa bb cc dd ee ff gg"}}});
    const BookText text(book);
    const auto lines = lay_out(book, text, U"", U"", 13, true);
    REQUIRE(lines.size() == 2);
    CHECK(shown(lines[0]) == "  aa bb cc dd");
    CHECK(shown(lines[1]) == "ee ff gg");
    CHECK(shown(lay_out(book, text, U"", U"", 14, true)[0]) == "  aa  bb cc dd");
}

TEST_CASE("every character of a book is on a page, in its place") {
    std::mt19937 random(20261225);
    for (int n = 0; n < 400; ++n) {
        const Book book = random_book(random);
        const BookText text(book);
        const Text author = from_utf8(book.author), title = from_utf8(book.title);
        const int width = 10 + static_cast<int>(random() % 70), height = 3 + static_cast<int>(random() % 40);
        const bool justify = random() % 2;
        const auto lines = lay_out(book, text, author, title, width, justify);
        const auto pages = paginate(lines, height);
        INFO("book " << n << ", width " << width << ", height " << height);
        std::map<std::pair<int, int>, std::vector<bool>> seen;
        int end = 0;
        bool fits = true, ordered = true, small = true, good_top = true;
        for (const PageRange& p : pages) {
            for (int i = end; i < p.first; ++i) CHECK(lines[static_cast<std::size_t>(i)].kind == LineKind::blank);
            small = small && p.end - p.first <= height;
            good_top = good_top && lines[static_cast<std::size_t>(p.first)].kind != LineKind::blank;
            for (int i = p.first; i < p.end; ++i) {
                const PageLine& l = lines[static_cast<std::size_t>(i)];
                CHECK((!l.new_page || i == p.first));
                if (l.kind == LineKind::blank || l.kind == LineKind::separator) continue;
                int x = 0;
                for (const auto& w : l.words()) {
                    ordered = ordered && w.x >= x;
                    x = w.x + columns_of(w.text);
                    auto& letters = seen[{l.chapter, l.block}];
                    letters.resize(l.source.size());
                    for (std::size_t k = 0; k < w.text.size(); ++k) letters[static_cast<std::size_t>(w.start) + k] = true;
                }
                fits = fits && x <= width;
            }
            end = p.end;
        }
        CHECK(fits);
        CHECK(ordered);
        CHECK(small);
        CHECK(good_top);
        for (const BookText::Part& p : text.parts()) {
            const auto& letters = seen[{p.chapter, p.block}];
            for (std::size_t i = 0; i < p.text.size(); ++i) {
                if (!is_space(p.text[i]) && (i >= letters.size() || !letters[i])) FAIL("lost: " << p.chapter << " " << p.block << " " << i);
            }
        }
    }
}

TEST_CASE("a heading is not left at the bottom of a page") {
    Book book;
    Chapter chapter;
    for (int i = 0; i < 7; ++i) chapter.blocks.push_back({Kind::paragraph, "Text"});
    chapter.blocks.push_back({Kind::heading, "Part"});
    chapter.blocks.push_back({Kind::paragraph, "More"});
    book.chapters.push_back(chapter);
    const BookText text(book);
    const auto lines = lay_out(book, text, U"", U"", 30, false);
    const auto pages = paginate(lines, 10);
    REQUIRE(pages.size() == 2);
    CHECK(lines[static_cast<std::size_t>(pages[1].first)].kind == LineKind::heading);
}
