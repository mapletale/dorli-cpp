// A book laid out in lines and pages. Knows nothing about the screen.
//
// Every line knows which characters of the paragraph it shows, and every word on it has its position in the paragraph,
// whatever the width of the page and the justification are.
#pragma once

#include <string>
#include <vector>

#include "notes.h"

namespace dorli {

enum class LineKind { text, heading, quote, author, blank, separator, title };

struct PageLine {
    struct Word {
        int x;                          // column inside the page
        int start;                      // in the paragraph
        TextView text;
    };
    TextView source;                    // the whole paragraph
    int start = 0, end = 0;
    LineKind kind = LineKind::text;
    int chapter = 0, block = 0;         // chapter -1 is the page with the title of the book
    int x = 0;                          // column inside the page
    int fill = 0;                       // the line is stretched to this width, if it is not 0
    bool new_page = false;

    Place place() const { return {chapter, block, start}; }
    std::vector<Word> words() const;
};

// Terminal columns of a text. Characters that are drawn together, like a letter with its accent, are counted together.
int columns_of(TextView text);
// Lines of a paragraph: the ranges of its characters. first and rest are the widths of the first line and of the others.
// A word wider than the line is cut.
std::vector<std::pair<int, int>> wrap_lines(TextView text, int first, int rest);

inline constexpr int title_page = -1;

// author and title: of the page with the title. The lines point into the texts, which have to outlive them.
std::vector<PageLine> lay_out(const Book& book, const BookText& text, TextView author, TextView title, int width, bool justify);

struct PageRange {
    int first, end;                     // lines
};
// Chapters start on a new page, empty lines never do, and a heading is not left alone at the bottom.
std::vector<PageRange> paginate(const std::vector<PageLine>& lines, int height);

}  // namespace dorli
