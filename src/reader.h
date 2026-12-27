// A book on the screen, in pages: one, or two side by side. The file of the book is never changed.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app.h"
#include "pages.h"

namespace dorli {

// The notes of the open book with their places in its text.
class BookNotes {
public:
    BookNotes(Library& library, std::string id, const BookText& text);

    struct Shown {
        int start, end;                 // the same for a bookmark
        std::size_t note;               // in all()
    };
    using Marks = std::vector<Shown>;

    void load();
    const std::vector<Json>& all() const { return all_; }
    const Marks& highlights(int chapter, int block) const { return marks(highlights_, chapter, block); }
    const Marks& bookmarks(int chapter, int block) const { return marks(bookmarks_, chapter, block); }
    // Empty if the text of the note is no longer in the book.
    const std::vector<Range>& places(const Json& note);
    // The highlight at a character, the shortest one if there are several.
    const Json* under(const Place& place) const;
    void save(const Json& note);
    void drop(const Json& note);

private:
    using Map = std::map<std::pair<int, int>, Marks>;
    static const Marks& marks(const Map& map, int chapter, int block);

    Library& library_;
    std::string id_;
    const BookText& text_;
    std::vector<Json> all_;
    Map highlights_, bookmarks_;
    std::map<std::string, std::vector<Range>> places_;      // by the id of the note; it takes time to find them
};

class Reader {
public:
    // position: from the card. note: the one to open the book at; the place of reading is then not changed until a
    // page is turned.
    Reader(App& app, std::string id, const Book& book, const Json& position, const std::optional<Json>& note);
    // The place could not be found in the text.
    bool lost() const { return lost_; }
    // Until the user leaves. The place is written to the card now and then, in the end and when the terminal closes.
    void run();
    bool at_the_end() { return percent() >= 100; }

private:
    using Word = Range;

    // ---------------------------------------------------------- reader.cpp: pages
    void lay_out_again();
    int page_count() const { return static_cast<int>(pages_.size()); }
    int step() const { return two_ ? 2 : 1; }
    std::pair<int, int> shown_lines() const;        // of the page, or of both
    std::size_t line_of(const Place& place) const;
    int page_of(const Place& place) const;
    Place top_place() const;
    double percent() const;
    void align();
    void turn(int page);
    void jump(const Place& place, bool remember = true);
    void go_back();
    void go_to_note(const Json& note);
    Json position() const;
    void save_place(bool leaving);
    bool handle(const std::string& key);            // false: the book is closed

    void contents();
    void go_to();
    void find(bool ask);
    void list_notes();
    void footnotes();
    void help();

    void draw();
    void draw_page(int page, int x);
    void draw_status();
    void draw_notes(int x, int y, const PageLine& line, const std::vector<PageLine::Word>& words);
    void draw_cursor(int x, int y, const PageLine& line, const std::vector<PageLine::Word>& words);
    void paint(int x, int y, const std::vector<PageLine::Word>& words, int start, int end, Style style);

    // ---------------------------------------------------------- reader_cursor.cpp: the cursor and what it can do
    const Text& source(const Place& place) const;
    std::vector<Word> words_at(int chapter, int block) const;
    std::vector<Word> words_on(const PageLine& line) const;     // that begin on this line
    static int column_of(const PageLine& line, int position);
    std::optional<Word> first_word() const;
    std::optional<Word> word_at(const Place& place) const;
    void show_word(const std::optional<Word>& word);
    void follow_page();                             // brings the cursor to the page
    void step_word(int step);
    void step_line(int step);
    bool move(const std::string& key);
    void start_cursor();
    void leave_cursor();
    std::pair<Place, Place> selection() const;      // or the word at the cursor
    std::string selected_text() const;
    std::optional<Json> note_here() const;
    bool cursor_key(const std::string& key);
    void menu();
    void highlight(const std::string& color);
    void choose_color();
    void comment();
    void comment_on_paragraph();
    void delete_note();
    void bookmark();
    void copy(bool with_source);
    void look_up();
    struct Reference {
        std::string text;
        const Link* link;
        Place source;
    };
    std::optional<Reference> link_at(const Word& word) const;
    std::vector<Reference> links_on(const PageLine& line) const;
    void follow(const Reference& reference);
    struct Hit {
        Word word;
        bool exact;                                 // the pointer is on the word, not beside it
    };
    std::optional<Hit> hit(int x, int y) const;
    void on_mouse(const Event& e);

    App& app_;
    Ui& ui_;
    std::string id_;
    const Book& book_;
    BookText text_;
    Text author_, title_;
    BookNotes notes_;
    std::optional<Json> note_;
    bool lost_ = false;

    Place place_{title_page, 0, 0};                 // of the first line on the page
    bool peeking_ = false;                          // only a note is looked at: the place of reading stays
    bool moved_ = false;                            // since the place was written to the card
    std::vector<Place> trail_;                      // left by jumps
    std::vector<PageLine> lines_;
    std::vector<PageRange> pages_;
    int laid_width_ = 0, laid_height_ = 0;
    bool laid_justified_ = false, two_ = false;
    int page_ = 0, page_width_ = 0, page_height_ = 0;

    Text needle_;
    std::optional<Place> found_;                    // the last result of the search

    std::optional<Word> cursor_, anchor_;           // the word under the cursor; the one where the selection began
    std::optional<int> goal_;                       // the column that is kept while the cursor goes up and down
    struct Press {
        int x, y;
        std::optional<Hit> hit;
        bool dragged = false;
    };
    std::optional<Press> press_;
    struct OnScreen {
        int x, y;                                   // of the page and of the line
        const PageLine* line;
    };
    std::vector<OnScreen> on_screen_;
};

// "yellow" -> "жёлтый"
std::string color_name(const std::string& color);

}  // namespace dorli
