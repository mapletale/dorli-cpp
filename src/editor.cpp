#include "editor.h"

#include <algorithm>

#include "unicode.h"

namespace dorli {

std::vector<std::pair<std::size_t, std::size_t>> wrap_rows(std::string_view text, int width) {
    width = std::max(width, 4);
    std::vector<std::pair<std::size_t, std::size_t>> rows;
    std::size_t start = 0;          // of the row
    std::size_t word = 0;           // where the row can be broken; not after start: nowhere
    int used = 0, used_at_word = 0;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            rows.emplace_back(start, i);
            start = word = ++i;
            used = 0;
            continue;
        }
        const std::size_t end = next_char(text, i);
        const int w = char_width(text.substr(i, end - i));
        if (used + w > width) {
            if (word > start) {
                rows.emplace_back(start, word);
                start = word;
                used -= used_at_word;
            } else {
                rows.emplace_back(start, i);
                start = word = i;
                used = 0;
            }
            continue;               // the same character once more, on the new row
        }
        used += w;
        if (text[i] == ' ' || text[i] == '\t') {
            word = end;
            used_at_word = used;
        }
        i = end;
    }
    rows.emplace_back(start, text.size());
    return rows;
}

TextField::TextField(Lines lines, std::string text) : lines_(lines), text_(valid_utf8(unix_lines(text))) {
    if (lines_ == Lines::one) std::replace(text_.begin(), text_.end(), '\n', ' ');
    original_ = text_;
    pos_ = text_.size();
}

void TextField::go(std::size_t pos) {
    pos_ = pos;
    goal_ = -1;
    if (!done_.empty()) done_.back().typing = false;
}

void TextField::replace(std::size_t at, std::size_t count, std::string_view with, bool typing) {
    if (count == 0 && with.empty()) return;
    undone_.clear();
    Change* last = done_.empty() ? nullptr : &done_.back();
    if (typing && count == 0 && last && last->typing && last->at + last->added.size() == at) {
        last->added += with;
    } else {
        done_.push_back({at, text_.substr(at, count), std::string(with), pos_, typing});
    }
    // One undo takes back a word, not a page.
    if (typing && (with == " " || with == "\n")) done_.back().typing = false;
    text_.replace(at, count, with);
    // A mark joins the letter before it, so the cursor may have to go to the end of the joined character.
    pos_ = at + with.size();
    if (pos_ < text_.size() && char_start(text_, pos_) != pos_) pos_ = next_char(text_, char_start(text_, pos_));
    goal_ = -1;
    rows_valid_ = false;
}

void TextField::set(std::string_view text) {
    selected_ = false;
    replace(0, text_.size(), valid_utf8(text));
}

bool TextField::click(int x, int y) {
    if (x < x_ || x >= x_ + width_ || y < y_ || y >= y_ + (lines_ == Lines::one ? 1 : height_)) return false;
    selected_ = false;
    if (lines_ == Lines::one) {
        std::size_t pos = 0;
        for (int column = 0; pos < text_.size();) {
            const std::size_t next = next_char(text_, pos);
            column += char_width(std::string_view(text_).substr(pos, next - pos));
            if (column > x - x_ + scroll_) break;
            pos = next;
        }
        go(pos);
    } else {
        go(at_column(std::min(top_ + static_cast<std::size_t>(y - y_), rows().size() - 1), x - x_));
    }
    return true;
}

void TextField::insert(std::string_view text) {
    std::string clean = valid_utf8(unix_lines(text));
    if (lines_ == Lines::one) {
        while (!clean.empty() && clean.back() == '\n') clean.pop_back();
        std::replace(clean.begin(), clean.end(), '\n', ' ');
    }
    if (clean.empty()) return;
    if (std::exchange(selected_, false)) {
        replace(0, text_.size(), clean);
    } else {
        replace(pos_, 0, clean);
    }
}

bool TextField::undo() {
    if (done_.empty()) return false;
    Change c = std::move(done_.back());
    done_.pop_back();
    text_.replace(c.at, c.added.size(), c.removed);
    pos_ = c.before;
    goal_ = -1;
    rows_valid_ = false;
    c.typing = false;
    undone_.push_back(std::move(c));
    return true;
}

bool TextField::redo() {
    if (undone_.empty()) return false;
    Change c = std::move(undone_.back());
    undone_.pop_back();
    text_.replace(c.at, c.removed.size(), c.added);
    pos_ = c.at + c.added.size();
    if (pos_ < text_.size() && char_start(text_, pos_) != pos_) pos_ = next_char(text_, char_start(text_, pos_));
    goal_ = -1;
    rows_valid_ = false;
    done_.push_back(std::move(c));
    return true;
}

const std::vector<std::pair<std::size_t, std::size_t>>& TextField::rows() {
    if (!rows_valid_) {
        rows_ = wrap_rows(text_, width_ - 1);       // the last column is for the cursor
        rows_valid_ = true;
    }
    return rows_;
}

std::size_t TextField::row_of(std::size_t pos) {
    const auto& all = rows();
    const auto after = std::upper_bound(all.begin(), all.end(), pos,
                                        [](std::size_t p, const auto& row) { return p < row.first; });
    return static_cast<std::size_t>(after - all.begin()) - 1;
}

std::size_t TextField::at_column(std::size_t row, int column) {
    const auto [begin, end] = rows()[row];
    std::size_t pos = begin;
    for (int x = 0; pos < end;) {
        const std::size_t next = next_char(text_, pos);
        x += char_width(std::string_view(text_).substr(pos, next - pos));
        if (x > column) break;
        // The end of a wrapped row is the start of the next one: stay before it.
        if (next == end && row + 1 < rows().size() && rows()[row + 1].first == end) break;
        pos = next;
    }
    return pos;
}

bool TextField::vertical(int step) {
    if (lines_ == Lines::one) return false;
    const std::size_t row = row_of(pos_);
    const std::size_t begin = rows()[row].first;
    const int goal = goal_ >= 0 ? goal_ : text_width(std::string_view(text_).substr(begin, pos_ - begin));
    const auto last = static_cast<long long>(rows().size()) - 1;
    const long long target = std::clamp<long long>(static_cast<long long>(row) + step, 0, last);
    go(at_column(static_cast<std::size_t>(target), goal));
    goal_ = goal;
    return true;
}

bool TextField::handle(const Event& e) {
    const bool many = lines_ == Lines::many;
    if (e.type == Event::Type::paste) {
        insert(e.text);
        return true;
    }
    if (e.type != Event::Type::key) return false;
    const std::string& k = e.text;
    const bool all = std::exchange(selected_, false);
    if (all && (e.typed || k == "Backspace" || k == "Del")) {
        replace(0, text_.size(), {});
        if (!e.typed) return true;
    }
    if (e.typed) {
        replace(pos_, 0, valid_utf8(e.text), true);
        return true;
    }
    if (k == "Enter" && many) {
        replace(pos_, 0, "\n", true);
    } else if (k == "Tab" && many) {
        replace(pos_, 0, "\t", true);
    } else if (k == "Left") {
        go(prev_char(text_, pos_));
    } else if (k == "Right") {
        go(next_char(text_, pos_));
    } else if (k == "C-Left") {
        go(word_left(text_, pos_));
    } else if (k == "C-Right") {
        go(word_right(text_, pos_));
    } else if (k == "Up" || k == "Down") {
        return vertical(k == "Up" ? -1 : 1);
    } else if (k == "PgUp" || k == "PgDn") {
        const int page = std::max(1, height_ - 1);
        return vertical(k == "PgUp" ? -page : page);
    } else if (k == "C-Home" || (!many && (k == "Home" || k == "C-a"))) {
        go(0);
    } else if (k == "C-End" || (!many && (k == "End" || k == "C-e"))) {
        go(text_.size());
    } else if (k == "Home" || k == "C-a") {
        go(rows()[row_of(pos_)].first);
    } else if (k == "End" || k == "C-e") {
        go(at_column(row_of(pos_), 1 << 30));
    } else if (k == "Backspace") {
        const std::size_t from = prev_char(text_, pos_);
        replace(from, pos_ - from, {});
    } else if (k == "Del") {
        replace(pos_, next_char(text_, pos_) - pos_, {});
    } else if (k == "C-Backspace" || k == "M-Backspace" || k == "C-w") {
        const std::size_t from = word_left(text_, pos_);
        replace(from, pos_ - from, {});
    } else if (k == "C-Del") {
        replace(pos_, word_right(text_, pos_) - pos_, {});
    } else if (k == "C-k") {
        const std::size_t end = std::min(text_.find('\n', pos_), text_.size());
        replace(pos_, end - pos_, {});
    } else if (k == "C-u") {
        const std::size_t line = pos_ == 0 ? std::string::npos : text_.rfind('\n', pos_ - 1);
        const std::size_t from = line == std::string::npos ? 0 : line + 1;
        replace(from, pos_ - from, {});
    } else if (k == "C-z") {
        undo();
    } else if (k == "C-y" || k == "C-S-z") {
        redo();
    } else if (k == "C-v" && clipboard) {
        selected_ = all;
        insert(clipboard());
    } else {
        return false;
    }
    return true;
}

void TextField::draw(Screen& screen, int x, int y, int width, int height, Style style) {
    x_ = x;
    y_ = y;
    if (selected_) style.reverse = !style.reverse;
    if (width != width_) rows_valid_ = false;
    width_ = std::max(2, width);
    height_ = std::max(1, height);
    const std::string_view text = text_;
    if (lines_ == Lines::one) {
        const int column = text_width(text.substr(0, pos_));
        if (column < scroll_) scroll_ = std::max(0, column - 4);
        if (column - scroll_ > width_ - 1) scroll_ = column - width_ + 1;
        screen.fill(x, y, width_, style);
        int at = 0;
        for (std::size_t i = 0; i < text.size();) {
            const std::size_t end = next_char(text, i);
            const std::string_view cluster = text.substr(i, end - i);
            const int w = char_width(cluster);
            if (at >= scroll_ && at + w - scroll_ <= width_) screen.put(x + at - scroll_, y, cluster, style);
            if (at - scroll_ > width_) break;
            at += w;
            i = end;
        }
        screen.cursor(x + column - scroll_, y);
        return;
    }
    const std::size_t row = row_of(pos_);
    const auto visible = static_cast<std::size_t>(height_);
    if (row < top_) top_ = row;
    if (row >= top_ + visible) top_ = row - visible + 1;
    if (top_ + visible > rows().size()) top_ = rows().size() > visible ? rows().size() - visible : 0;
    for (int i = 0; i < height_; ++i) {
        screen.fill(x, y + i, width_, style);
        const std::size_t r = top_ + static_cast<std::size_t>(i);
        if (r >= rows().size()) continue;
        const auto [begin, end] = rows()[r];
        screen.put(x, y + i, text.substr(begin, end - begin), style, width_);
    }
    const std::size_t begin = rows()[row].first;
    screen.cursor(x + text_width(text.substr(begin, pos_ - begin)), y + static_cast<int>(row - top_));
}

}  // namespace dorli
