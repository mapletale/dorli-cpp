// The picture of the terminal in memory. Only what has changed is sent.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace dorli {

struct Style {
    std::int16_t fg = -1;       // -1 the colour of the terminal, 0-255 the palette
    std::int16_t bg = -1;
    bool bold = false;
    bool reverse = false;
    bool underline = false;
    bool operator==(const Style&) const = default;
};

struct Cell {
    std::string text = " ";     // one visible character; empty in the second column of a wide one
    Style style;
    bool operator==(const Cell&) const = default;
};

class Screen {
public:
    Screen(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    void resize(int width, int height);     // clears the picture; everything will be sent again
    void clear(Style style = {});

    // Draws text from column x and returns the column after it. What does not fit into the window, or into
    // max_width columns, is cut off by whole characters.
    int put(int x, int y, std::string_view text, Style style = {}, int max_width = -1);
    void fill(int x, int y, int width, Style style = {}, std::string_view what = " ");
    // Another style for what is drawn there already.
    void tint(int x, int y, int width, Style style);
    void frame(int x, int y, int width, int height, std::string_view title, Style style = {});

    void cursor(int x, int y) { cursor_x_ = x, cursor_y_ = y; }
    void hide_cursor() { cursor_x_ = -1; }

    // What to send to the terminal to make it show the picture.
    std::string update();
    void repaint() { shown_.clear(); }

    const Cell& at(int x, int y) const { return cells_[index(x, y)]; }
    std::string row(int y) const;           // text of a row, for tests

private:
    std::size_t index(int x, int y) const {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x);
    }
    void set(int x, int y, std::string text, int width, Style style);

    int width_, height_;
    int cursor_x_ = -1, cursor_y_ = 0;
    std::vector<Cell> cells_, shown_;
};

}  // namespace dorli
