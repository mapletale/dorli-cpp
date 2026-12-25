// What the readers of all the formats share; see books.h.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "books.h"
#include "text.h"
#include "xml.h"
#include "archive.h"

namespace dorli::parsing {

// The address of a site, or a place inside the book: a file and an id in it.
struct Key {
    bool site = false;
    Text file;
    Text id;
    auto operator<=>(const Key&) const = default;
};

// Links and their targets while a book is parsed. They travel inside the text as characters for private use, so
// whatever happens to the text on the way, they stay at their words. finish() takes them out.
inline constexpr char32_t link_mark = 0xF0000, target_mark = 0x100000, end_mark = 0xFFFFD;

inline bool is_mark(char32_t c) { return c >= 0xF0000 && c <= 0x10FFFD; }
Text unmark(TextView text);
Text only_marks(TextView text);

class Marks {
public:
    // What to put before a link; end_mark goes after it. Empty if there is no such link.
    Text link(const std::optional<Key>& key);
    Text target(const Key& key);

    struct Found {
        std::size_t start, end;
        const Key* key;
    };
    struct Clean {
        Text text;
        std::vector<Found> links;
        std::vector<std::pair<std::size_t, const Key*>> targets;
    };
    Clean take_out(TextView text) const;
    bool any_links() const { return !links_.empty(); }

private:
    static constexpr std::size_t max_marks = 0xFFF0;
    std::vector<Key> links_;
    std::vector<Key> targets_;
};

struct RawBlock {
    Kind kind;
    Text text;
};

struct RawChapter {
    std::optional<Text> title{};
    std::vector<RawBlock> blocks{};
};

struct RawBook {
    explicit RawBook(std::string f) : format(std::move(f)) {}
    std::string format;
    Text title;
    Text author;
    std::vector<RawChapter> chapters;
    Marks marks;
    int damaged = 0;
};

// One paragraph: invisible characters are removed, white space is collapsed.
Text clean(TextView text);
bool is_separator(TextView text);
// The number of a footnote in brackets, with its marks outside of them.
Text bracket(TextView text);
// Adds a block; there are no empty texts and no two breaks together.
void add(std::vector<RawBlock>& blocks, Kind kind, TextView text);

// What formats without real chapters give: blocks and headings with a level.
struct Item {
    enum class Type { block, ids } type = Type::block;      // ids: only a place, nothing to show
    Kind kind = Kind::paragraph;
    Text text{};
    int level = 0;
    std::vector<Text> ids{};
};
inline Item item(Kind kind, Text text, int level = 0) { return {Item::Type::block, kind, std::move(text), level, {}}; }

using Breaks = std::map<Text, Text>;        // id -> title of the chapter that starts there
// A new chapter starts at every heading of split_level or higher, and at the ids listed in breaks.
std::vector<RawChapter> to_chapters(const std::vector<Item>& items, int split_level,
                                    std::optional<Text> first_title = {}, const Breaks* breaks = nullptr);
// The level of the headings that start chapters. alone: the only heading of the highest level, if there are
// lower ones; it is the title of the book.
struct Levels {
    int split = 1;
    int alone = 0;
};
Levels heading_levels(const std::vector<Item>& items);

// Footnotes kept apart from the text: numbered as they are met, listed in the last chapter.
class Notes {
public:
    explicit Notes(Marks& marks) : marks_(marks) {}
    Text ref(const Text& key, const Text& label = {});
    std::size_t count() const { return order_.size(); }
    void add_chapter(RawBook& book, bool keys_are_labels = false);

    std::map<Text, std::vector<Text>> text;

private:
    Marks& marks_;
    std::vector<Text> order_;
    std::map<Text, std::size_t> numbers_;
};

// Is it the address of a site?
bool is_address(TextView href);
std::vector<Item> html_items(TextView page, Marks& marks, const Text& path = {});
// The text of an FB2 element: links to notes are in brackets, pictures are dropped.
Text plain(const Element* e);
// The value of the first attribute whose name ends with "href".
Text href(const Element& e);
Text decimal(std::size_t n);

RawBook load_fb2(std::string_view data);
RawBook load_epub(Zip& zip);
RawBook load_docx(Zip& zip);
RawBook load_odt(Zip& zip);
RawBook load_html(TextView text);
RawBook load_markdown(TextView text);
RawBook load_text(TextView text);

// The text of one line of Markdown without its signs. names: of the addresses for links like [text][name].
Text markdown_line(TextView line, const std::set<Text>& names = {});

// The path and the tree of the package file inside an EPUB.
std::pair<Text, Xml> epub_package(Zip& zip);

}  // namespace dorli::parsing
