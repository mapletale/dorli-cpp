// Places in books, bookmarks, highlights and comments.
//
// They live in the card, never in the file of the book, in the form of Dornix Library:
//
//     bookmark   {"id", "created", "changed", "name", "chapter", "percent", "place": anchor}
//     highlight  {"id", "created", "changed", "color", "comment", "chapter", "percent",
//                 "parts": [anchor of the piece in each paragraph]}
//
// A highlight without a colour is a comment on a whole paragraph. An anchor is the chapter, the paragraph and the
// characters, with the quote and a little text around it: if the text has moved, in a new version of the file or of the
// program, the place is found again by the quote. If it is not found, the note is still kept.
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "books.h"
#include "json.h"
#include "text.h"

namespace dorli {

// The texts of a book by characters: positions are numbers of code points.
class BookText {
public:
    explicit BookText(const Book& book);

    struct Part {
        int chapter, block;             // block -1 is the title of the chapter
        Text text;
    };
    // All the paragraphs in the order of the book, with the titles of the chapters that have one.
    const std::vector<Part>& parts() const { return parts_; }
    // nullptr if there is no such paragraph.
    const Text* find(int chapter, int block) const;
    // The number of the paragraph in parts(), or of the next one.
    std::size_t index(int chapter, int block) const;
    // The title of the chapter, or of the nearest one before it that has a title.
    std::string title_at(int chapter) const;

private:
    std::vector<Part> parts_;
    std::vector<std::size_t> chapters_;     // where each one begins
    std::vector<bool> titled_;
    Text empty_;
};

struct Range {
    int chapter = 0, block = 0, start = 0, end = 0;
    Place place() const { return {chapter, block, start}; }
    auto operator<=>(const Range&) const = default;
};

// ---------------------------------------------------------- anchors
// end < 0: a short quote is taken.
Json make_anchor(const BookText& book, Place place, int end = -1);
// Where the text of the anchor begins now.
std::optional<Place> find_place(const BookText& book, const Json& anchor);
// The same for the whole piece of text. A quote that was corrected a little is found by its two ends.
std::optional<Range> find_range(const BookText& book, const Json& anchor);

// ---------------------------------------------------------- words
// The pieces of a paragraph where the cursor stops: those with a letter or a digit.
std::vector<std::pair<int, int>> words_of(TextView text);
// The end of a word without the number of a footnote after it: "fox[1]".
int without_reference(TextView text, int start, int end);
// The word itself, without the quotes and commas around it.
std::pair<int, int> core_of(TextView text, int start, int end);

// ---------------------------------------------------------- notes
inline constexpr std::array<const char*, 6> note_colors = {"yellow", "green", "blue", "pink", "orange", "purple"};
// Its number from 0; -1: there is none.
int color_index(const std::string& color);

Json new_bookmark(const BookText& book, Place place, const std::string& name);
// The end is not included.
Json new_highlight(const BookText& book, Place start, Place end, const std::string& color, const std::string& comment);

// 12.345 -> 12.3
double one_digit(double n);

bool is_bookmark(const Json& note);
// Has it all that a note needs? Those of cards have been checked already.
bool is_note(const Json& note);
// The pieces of text; for a bookmark, an empty one. Nothing if they are lost.
std::vector<Range> places_of(const BookText& book, const Json& note);
std::string quote_of(const Json& note);         // the highlighted text, or the text at a bookmark
std::string caption_of(const Json& note);       // what the user has written
std::vector<Json> notes_of(const Json& card);   // the bookmarks, then the highlights
Place first_place(const Json& note);            // as it was when the note was made

// Adds the note to the card, or replaces the one with the same id.
void put_note(Json& card, const Json& note);
// False if it is not there.
bool drop_note(Json& card, const std::string& id);
const Json* find_note(const Json& card, const std::string& id);

// ---------------------------------------------------------- Markdown
struct NoteLabels {
    std::string about, bookmark, comment;
    std::function<std::string(const std::string&)> color;
};
// notes: in the order to print them.
std::string notes_as_markdown(const Json& card, const std::vector<Json>& notes, const NoteLabels& labels);

}  // namespace dorli
