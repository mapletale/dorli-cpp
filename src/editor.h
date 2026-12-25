// Fields for typing text, with undo and redo.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "input.h"
#include "screen.h"

namespace dorli {

// Rows of a text wrapped by words: [begin, end) byte offsets. A line break is in no row.
std::vector<std::pair<std::size_t, std::size_t>> wrap_rows(std::string_view text, int width);

class TextField {
public:
    enum class Lines { one, many };

    explicit TextField(Lines lines, std::string text = {});

    const std::string& text() const { return text_; }
    std::size_t position() const { return pos_; }
    bool changed() const { return text_ != original_; }

    // Returns false if the key means nothing here.
    bool handle(const Event& e);
    void insert(std::string_view text);     // as typed or pasted by the user
    void set(std::string_view text);        // another text, that one undo takes back
    // What is typed or pasted next takes the place of the whole text; any other key keeps it.
    void select_all() { selected_ = !text_.empty(); }
    // Puts the cursor at this place of the screen. False if it is outside of the field.
    bool click(int x, int y);
    bool undo();
    bool redo();

    // Draws the field and puts the cursor into it.
    void draw(Screen& screen, int x, int y, int width, int height, Style style);

    std::function<std::string()> clipboard; // for Ctrl+V; may be empty

private:
    struct Change {
        std::size_t at;
        std::string removed, added;
        std::size_t before;                 // the cursor before the change
        bool typing;                        // may grow while the user goes on typing
    };

    void replace(std::size_t at, std::size_t count, std::string_view with, bool typing = false);
    void go(std::size_t pos);
    bool vertical(int rows);
    const std::vector<std::pair<std::size_t, std::size_t>>& rows();
    std::size_t row_of(std::size_t pos);
    std::size_t at_column(std::size_t row, int column);

    Lines lines_;
    bool selected_ = false;
    std::string text_, original_;
    std::size_t pos_ = 0;
    int goal_ = -1;                         // the column kept while the cursor goes up and down
    int x_ = 0, y_ = 0, width_ = 40, height_ = 5;       // where it was drawn
    std::size_t top_ = 0;                   // the first row shown
    int scroll_ = 0;                        // the first column shown, in a field of one line
    std::vector<Change> done_, undone_;
    std::vector<std::pair<std::size_t, std::size_t>> rows_;
    bool rows_valid_ = false;
};

}  // namespace dorli
