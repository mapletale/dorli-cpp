// The card: all the facts about a book, or the common ones of several books, with editing.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "layout.h"
#include "ui.h"

namespace dorli {

class App;

// The name of a field of the card in the language of the interface.
std::string field_title(const std::string& field);
// Its value as one text.
std::string field_text(const Json& card, const std::string& field);
bool is_list_field(const std::string& field);

// Keys work on the selected field; every change is saved at once in all the books. The card is drawn as boxes in one
// or two columns that scroll together.
class CardWindow {
public:
    CardWindow(App& app, std::vector<std::string> ids);

    // Returns the filter that the user has chosen by a value of the card, or an empty text.
    std::string run();
    // Only the window of one field, without the card.
    void edit(const std::string& field);

private:
    // A row of a box. A long text (annotation) is one box: its frame shows that it is selected.
    struct BoxRow {
        Line line;
        std::string field;
        bool is_long = false;
        bool edge = false;              // the upper or the lower line of the frame
    };
    using Rows = std::vector<BoxRow>;
    struct Column {
        int x, w;
        Rows rows;
    };
    struct Span {
        std::size_t column = 0;
        int first = 0, last = 0;
    };

    bool load();                        // false if no card can be read; what is shown stays then
    std::map<std::string, Span> spans(std::vector<std::string>* order = nullptr) const;
    bool move(const Event& e);
    std::string ask_filter();
    std::string on_mouse(const Event& e);
    void revert();
    void ask_ai(const Event& e);        // C-p, C-v or a text that was pasted
    void save(const std::string& field, const Json& value);
    Json place(const std::string& field) const;
    void draw();
    void draw_keys(int y);
    Rows box(const std::string& title, const Lines& lines, int w, const std::vector<std::string>& fields, bool is_long = false) const;
    Rows fields_box(const std::string& title, const std::vector<std::string>& fields, int w) const;
    Lines value_lines(const std::string& field, int w) const;
    Lines file_lines(int w) const;
    std::vector<Column> columns(int w) const;

    App& app_;
    std::vector<std::string> ids_;
    std::string field_ = "title";
    int top_ = 0, rows_ = 1;
    bool follow_ = true;                // scroll to the selected field at the next drawing

    // Of many books only what the window shows is kept: there may be tens of thousands.
    struct Shown {
        Json card;                      // the first one
        int count = 0;
        std::vector<std::string> titles;
        std::set<std::string> edited;
        std::map<std::string, std::optional<std::string>> values;      // the common values; nothing if they differ
    };
    Shown shown_;
    std::vector<Column> columns_;
    struct Key {
        int from, to;
        std::string name;
    };
    std::vector<Key> keys_;
};

}  // namespace dorli
