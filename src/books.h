// Reading books: FB2, FB2.ZIP, EPUB, DOCX, ODT, HTML, Markdown and plain text.
//
// Every format is turned into the same simple model, the one of Dornix Library: chapters with paragraphs of
// several kinds. Pictures, styles and fonts are dropped on purpose.
#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dorli {

enum class Kind {
    paragraph,
    heading,        // of a section inside a chapter
    verse,          // kept as a line
    quote,          // an epigraph, a citation
    author,         // of the epigraph
    gap,            // one empty line
    separator,      // a break between scenes, "* * *"
};
const char* kind_name(Kind kind);       // as Dornix Library writes it: "p", "h", "v", "q", "a", "gap", "sep"

struct Block {
    Kind kind;
    std::string text;                   // empty in breaks, and where there was only a place that links lead to
};

struct Chapter {
    std::string title;                  // may be empty
    std::vector<Block> blocks;
};

// Positions are numbers of code points, as in the notes of Dornix Library; see byte_offset().
struct Place {
    int chapter = 0;
    int block = 0;                      // -1 is the title of the chapter
    int start = 0;
    auto operator<=>(const Place&) const = default;
};

struct Link {
    int start, end;                     // the text of the link
    Place place;                        // where it leads inside the book
    std::string address;                // or the address of a site
};

struct Book {
    std::string title;
    std::string author;
    std::string format;                 // "fb2", "epub", "docx", "odt", "html", "md", "txt"
    std::vector<Chapter> chapters;
    std::map<std::pair<int, int>, std::vector<Link>> links;     // by chapter and block
    int damaged = 0;                    // parts that could not be read and were left out
};

class BookError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// It has to grow when a change can move paragraphs or characters: places in books are stored together with this
// number. Equal numbers here and in Dornix Library mean equal places.
inline constexpr int parser_version = 4;

// name: of the file, its extension tells the format. codec: of a text file, if the user has chosen one.
// Throws BookError.
Book load_book(std::string_view name, std::string_view data, const std::string& codec = "");

bool can_read(std::string_view name);

// The paragraphs of the footnote that starts at this place.
std::vector<std::string> note_text(const Book& book, const Place& place);

// The byte where the character with this number starts; the end of the text if there are fewer characters.
std::size_t byte_offset(std::string_view text, int position);

}  // namespace dorli
