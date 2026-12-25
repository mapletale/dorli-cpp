#include "screen.h"

#include <algorithm>

#include "unicode.h"

namespace dorli {

namespace {

void add_color(std::string& out, int color, int base) {
    if (color < 0) return;
    if (color < 8) {
        out += ';' + std::to_string(base + color);
    } else if (color < 16) {
        out += ';' + std::to_string(base + 60 + color - 8);
    } else {
        out += ';' + std::to_string(base + 8) + ";5;" + std::to_string(color);
    }
}

std::string style_sequence(const Style& s) {
    std::string out = "\x1b[0";
    if (s.bold) out += ";1";
    if (s.underline) out += ";4";
    if (s.reverse) out += ";7";
    add_color(out, s.fg, 30);
    add_color(out, s.bg, 40);
    return out + 'm';
}

std::string move_to(int x, int y) {
    return "\x1b[" + std::to_string(y + 1) + ';' + std::to_string(x + 1) + 'H';
}

}  // namespace

Screen::Screen(int width, int height) : width_(0), height_(0) { resize(width, height); }

void Screen::resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    cells_.assign(index(0, height_), Cell{});
    shown_.clear();
    cursor_x_ = -1;
}

void Screen::clear(Style style) { std::fill(cells_.begin(), cells_.end(), Cell{" ", style}); }

void Screen::set(int x, int y, std::string text, int width, Style style) {
    // A wide character of which one half is written over disappears as a whole.
    if (cells_[index(x, y)].text.empty() && x > 0) cells_[index(x - 1, y)].text = " ";
    const int after = x + width;
    if (after < width_ && cells_[index(after, y)].text.empty()) cells_[index(after, y)].text = " ";
    cells_[index(x, y)] = {std::move(text), style};
    if (width == 2) cells_[index(x + 1, y)] = {"", style};
}

int Screen::put(int x, int y, std::string_view text, Style style, int max_width) {
    if (y < 0 || y >= height_) return x;
    const int end = max_width < 0 ? width_ : std::min(width_, x + max_width);
    for (std::size_t i = 0; i < text.size() && x < end;) {
        const std::size_t next = next_char(text, i);
        const std::string_view cluster = text.substr(i, next - i);
        const int w = char_width(cluster);
        if (x + w > end) break;
        i = next;
        if (x < 0) {
            x += w;
            continue;
        }
        const std::string sign = shown(cluster);
        if (w > 2 || (w == 2 && sign.size() == 2 && sign[0] == '^')) {      // a tab, ^X: a column for each
            for (const char c : sign) set(x++, y, std::string(1, c), 1, style);
        } else {
            set(x, y, sign, w, style);
            x += w;
        }
    }
    return x;
}

void Screen::fill(int x, int y, int width, Style style, std::string_view what) {
    if (y < 0 || y >= height_) return;
    for (int i = std::max(0, x); i < std::min(width_, x + width); ++i) set(i, y, std::string(what), 1, style);
}

void Screen::tint(int x, int y, int width, Style style) {
    if (y < 0 || y >= height_) return;
    for (int i = std::max(0, x); i < std::min(width_, x + width); ++i) cells_[index(i, y)].style = style;
}

void Screen::frame(int x, int y, int width, int height, std::string_view title, Style style) {
    if (width < 2 || height < 2) return;
    for (int i = 0; i < height; ++i) {
        const bool top = i == 0, bottom = i == height - 1;
        fill(x + 1, y + i, width - 2, style, top || bottom ? "─" : " ");
        put(x, y + i, top ? "┌" : bottom ? "└" : "│", style);
        put(x + width - 1, y + i, top ? "┐" : bottom ? "┘" : "│", style);
    }
    if (!title.empty() && width > 6) {
        const int end = put(x + 2, y, " ", style);
        put(put(end, y, title, style, width - 6), y, " ", style);
    }
}

std::string Screen::row(int y) const {
    std::string out;
    for (int x = 0; x < width_; ++x) out += at(x, y).text;
    return out;
}

std::string Screen::update() {
    std::string out = "\x1b[?25l";
    const bool all = shown_.size() != cells_.size();
    if (all) out += "\x1b[0m\x1b[2J";
    Style style;
    bool styled = false;
    for (int y = 0; y < height_; ++y) {
        int pen = -1;                               // the column where the terminal is; -1: not known
        for (int x = 0; x < width_; ++x) {
            const Cell& cell = at(x, y);
            if (cell.text.empty()) continue;        // sent with the first half
            const bool wide = x + 1 < width_ && at(x + 1, y).text.empty();
            const bool same = !all && cell == shown_[index(x, y)] &&
                              (x + 1 >= width_ || at(x + 1, y).text.empty() == shown_[index(x + 1, y)].text.empty());
            if (same) continue;
            if (pen != x) out += move_to(x, y);
            if (!styled || style != cell.style) {
                out += style_sequence(cell.style);
                style = cell.style;
                styled = true;
            }
            const bool uncertain = uncertain_width(cell.text);
            if (wide && uncertain) {
                // If the terminal thinks the character is narrow, no old text stays in its second column.
                out += "  " + move_to(x, y);
            }
            out += cell.text;
            pen = uncertain ? -1 : x + 1;
        }
    }
    if (styled) out += "\x1b[0m";
    if (cursor_x_ >= 0 && cursor_x_ < width_ && cursor_y_ >= 0 && cursor_y_ < height_) {
        out += move_to(cursor_x_, cursor_y_) + "\x1b[?25h";
    }
    shown_ = cells_;
    return out;
}

}  // namespace dorli
