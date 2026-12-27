// The cursor in a book: moving by words, selecting, and what can be done with the selection.
//
// The cursor and the ends of the selection are words of the text, so they do not depend on the width of the page.
#include <algorithm>
#include <cstdlib>
#include <functional>

#include "reader.h"
#include "times.h"
#include "translate.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

std::string one_line(const std::string& text) { return to_utf8(join(split_words(from_utf8(text)), U" ")); }

std::pair<int, int> block_of(const Place& p) { return {p.chapter, p.block}; }

}  // namespace

std::string color_name(const std::string& color) {
    static constexpr std::array<const char*, 6> names = {to_translate("yellow"), to_translate("green"),  to_translate("blue"),
                                                         to_translate("pink"),   to_translate("orange"), to_translate("purple")};
    const int i = color_index(color);
    return i < 0 ? tr("comment") : tr(names[static_cast<std::size_t>(i)]);
}

// ---------------------------------------------------------------- where the cursor is
const Text& Reader::source(const Place& place) const {
    static const Text none;
    const Text* text = text_.find(place.chapter, place.block);
    return text ? *text : none;
}

std::vector<Reader::Word> Reader::words_at(int chapter, int block) const {
    std::vector<Word> out;
    for (const auto& [a, b] : words_of(source({chapter, block, 0}))) out.push_back({chapter, block, a, b});
    return out;
}

std::vector<Reader::Word> Reader::words_on(const PageLine& line) const {
    if (line.chapter < 0 || line.kind == LineKind::blank || line.kind == LineKind::separator) return {};
    std::vector<Word> out = words_at(line.chapter, line.block);
    std::erase_if(out, [&](const Word& w) { return w.start < line.start || w.start >= line.end; });
    return out;
}

int Reader::column_of(const PageLine& line, int position) {
    for (const PageLine::Word& w : line.words()) {
        if (w.start <= position && position < w.start + static_cast<int>(w.text.size())) {
            return w.x + columns_of(w.text.substr(0, static_cast<std::size_t>(position - w.start)));
        }
    }
    return line.x;
}

// Of the text on the page rather than of a heading.
std::optional<Reader::Word> Reader::first_word() const {
    const auto [first, end] = shown_lines();
    for (const bool headings : {false, true}) {
        for (int i = first; i < end; ++i) {
            const PageLine& line = lines_[static_cast<std::size_t>(i)];
            if (!headings && line.kind == LineKind::heading) continue;
            if (const auto words = words_on(line); !words.empty()) return words.front();
        }
    }
    return std::nullopt;
}

std::optional<Reader::Word> Reader::word_at(const Place& place) const {
    const auto words = words_at(place.chapter, place.block);
    if (words.empty()) return std::nullopt;
    const auto found = std::find_if(words.begin(), words.end(), [&](const Word& w) { return w.end > place.start; });
    return found == words.end() ? words.back() : *found;
}

void Reader::show_word(const std::optional<Word>& word) {
    if (!word) return;
    cursor_ = word;
    const int page = page_of(word->place());
    if (page < page_ || page >= page_ + step()) turn(page);
}

void Reader::follow_page() {
    if (!cursor_) return;
    const int page = page_of(cursor_->place());
    if (page < page_ || page >= page_ + step()) cursor_ = first_word().value_or(*cursor_);
}

void Reader::step_word(int step) {
    const auto words = words_at(cursor_->chapter, cursor_->block);
    const auto now = std::find_if(words.begin(), words.end(), [&](const Word& w) { return w.start == cursor_->start; });
    const auto i = (now == words.end() ? 0 : now - words.begin()) + step;
    if (i >= 0 && i < static_cast<std::ptrdiff_t>(words.size())) return show_word(words[static_cast<std::size_t>(i)]);
    const auto& parts = text_.parts();
    for (auto p = static_cast<std::ptrdiff_t>(text_.index(cursor_->chapter, cursor_->block)) + step;
         p >= 0 && p < static_cast<std::ptrdiff_t>(parts.size()); p += step) {
        const BookText::Part& part = parts[static_cast<std::size_t>(p)];
        const auto next = words_at(part.chapter, part.block);
        if (!next.empty()) return show_word(step > 0 ? next.front() : next.back());
    }
}

void Reader::step_line(int step) {
    auto i = static_cast<std::ptrdiff_t>(line_of(cursor_->place()));
    if (!goal_) goal_ = column_of(lines_[static_cast<std::size_t>(i)], cursor_->start);
    for (i += step; i >= 0 && i < static_cast<std::ptrdiff_t>(lines_.size()); i += step) {
        const PageLine& line = lines_[static_cast<std::size_t>(i)];
        const auto words = words_on(line);
        if (words.empty()) continue;
        const auto far = [&](const Word& w) { return std::abs(column_of(line, w.start) - *goal_); };
        return show_word(*std::min_element(words.begin(), words.end(), [&](const Word& a, const Word& b) { return far(a) < far(b); }));
    }
}

// Returns false if the key does not move the cursor.
bool Reader::move(const std::string& k) {
    if (k == "Up" || k == "Down") {
        step_line(k == "Down" ? 1 : -1);
        return true;
    }
    goal_.reset();
    if (k == "Left" || k == "Right") {
        step_word(k == "Right" ? 1 : -1);
    } else if (k == "Home" || k == "End") {
        const auto words = words_on(lines_[line_of(cursor_->place())]);
        if (!words.empty()) cursor_ = k == "Home" ? words.front() : words.back();
    } else if (k == "PgUp" || k == "PgDn" || k == "C-Home" || k == "C-End") {
        const int page = k == "PgUp" ? page_ - step() : k == "PgDn" ? page_ + step() : k == "C-Home" ? 0 : page_count() - 1;
        if (page >= 0 && page < page_count()) {
            turn(page);
            cursor_ = first_word().value_or(*cursor_);
        }
    } else {
        return false;
    }
    return true;
}

void Reader::start_cursor() {
    cursor_ = first_word();
    anchor_.reset();
    goal_.reset();
}

void Reader::leave_cursor() {
    cursor_.reset();
    anchor_.reset();
}

// ---------------------------------------------------------------- the selection
std::pair<Place, Place> Reader::selection() const {
    const Word first = std::min(anchor_.value_or(*cursor_), *cursor_), last = std::max(anchor_.value_or(*cursor_), *cursor_);
    const Text& text = source(last.place());
    if (first == last) {
        const auto [a, b] = core_of(text, last.start, last.end);
        return {{last.chapter, last.block, a}, {last.chapter, last.block, b}};
    }
    int end = last.end;
    while (end > last.start + 1 && text[static_cast<std::size_t>(end) - 1] == 0x2014) --end;
    return {first.place(), {last.chapter, last.block, without_reference(text, last.start, end)}};
}

std::string Reader::selected_text() const {
    const auto [start, end] = selection();
    std::string out;
    for (std::size_t i = text_.index(start.chapter, start.block); i < text_.parts().size(); ++i) {
        const BookText::Part& p = text_.parts()[i];
        const std::pair here(p.chapter, p.block);
        if (here > block_of(end)) break;
        const auto a = static_cast<std::size_t>(here == block_of(start) ? start.start : 0);
        const auto b = here == block_of(end) ? static_cast<std::size_t>(end.start) : p.text.size();
        if (b > a) out += (out.empty() ? "" : "\n") + to_utf8(TextView(p.text).substr(a, b - a));
    }
    return printable(out);
}

// The note under the cursor; with a selection, the one on exactly the same text.
std::optional<Json> Reader::note_here() const {
    if (!cursor_) return std::nullopt;
    const auto [start, end] = selection();
    if (!anchor_) {
        const Json* found = notes_.under(cursor_->place());
        if (!found) found = notes_.under(start);
        return found ? std::optional(*found) : std::nullopt;
    }
    if (block_of(start) == block_of(end)) {
        for (const BookNotes::Shown& s : notes_.highlights(start.chapter, start.block)) {
            if (s.start == start.start && s.end == end.start) return std::optional<Json>(std::in_place, notes_.all()[s.note]);
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- the keys
// Returns false if the key means the same as without the cursor.
bool Reader::cursor_key(const std::string& k) {
    if (k == "Esc") {
        if (anchor_) {
            anchor_.reset();
        } else {
            leave_cursor();
        }
    } else if (k.starts_with("S-") && k != "S-F7" && k != "S-Tab") {
        const auto before = cursor_;
        if (!anchor_) anchor_ = before;
        if (!move(k.substr(2))) return false;
    } else if (move(k)) {
        // moved
    } else if (k == " ") {
        anchor_ = anchor_ ? std::nullopt : cursor_;
    } else if (k == "Enter") {
        const auto link = anchor_ ? std::nullopt : link_at(*cursor_);
        if (link) {
            follow(*link);
        } else {
            menu();
        }
    } else if (k == "v" || k == "V") {
        leave_cursor();
    } else if (k == "h" || k == "H") {
        highlight(app_.settings.highlight);
    } else if (k.size() == 1 && k[0] >= '1' && k[0] <= '6') {
        highlight(note_colors[static_cast<std::size_t>(k[0] - '1')]);
    } else if (k == "c" || k == "C") {
        comment();
    } else if (k == "Del") {
        delete_note();
    } else if (k == "y" || k == "Y") {
        copy(true);
    } else if (k == "C-c" || k == "C-Ins") {
        copy(false);
    } else if (k == "t" || k == "T") {
        look_up();
    } else {
        return false;
    }
    return true;
}

// What can be done here.
void Reader::menu() {
    const auto note = note_here();
    const std::string last = app_.settings.highlight;
    std::vector<std::pair<std::string, std::function<void()>>> all;
    all.reserve(9);
    if (note) {
        all.emplace_back(note->value("comment", "").empty() ? tr("Add a comment") : tr("Edit the comment"), [this] { comment(); });
        all.emplace_back(tr("Another color..."), [this] { choose_color(); });
        all.emplace_back(tr("Delete the note"), [this] { delete_note(); });
    } else {
        all.emplace_back(filled(tr("Highlight: %s"), {color_name(last)}), [this, last] { highlight(last); });
        all.emplace_back(tr("Highlight in another color..."), [this] { choose_color(); });
        if (anchor_) all.emplace_back(tr("Comment on the selected text..."), [this] { comment(); });
    }
    if (!anchor_ && !(note && note->value("color", "").empty())) {
        all.emplace_back(tr("Comment on the paragraph..."), [this] { comment_on_paragraph(); });
    }
    all.emplace_back(tr("Translate"), [this] { look_up(); });
    all.emplace_back(tr("Bookmark..."), [this] { bookmark(); });
    all.emplace_back(tr("Copy with the author and the title"), [this] { copy(true); });
    all.emplace_back(tr("Copy the text only"), [this] { copy(false); });
    all.emplace_back(tr("All notes of the book..."), [this] { list_notes(); });
    std::vector<Ui::Item> items;
    for (const auto& [text, action] : all) items.push_back({text});
    if (const auto i = ui_.choose(clipped(one_line(selected_text()), 40), items, 0, tr("Enter - choose, Esc - back"))) all[*i].second();
}

// ---------------------------------------------------------------- notes
void Reader::highlight(const std::string& color) {
    if (auto note = note_here()) {
        (*note)["color"] = color;
        (*note)["changed"] = utc_now();
        notes_.save(*note);
    } else {
        const auto [start, end] = selection();
        notes_.save(new_highlight(text_, start, end, color, ""));
    }
    anchor_.reset();
    if (app_.settings.highlight != color) {
        app_.settings.highlight = color;
        app_.save_settings();
    }
    app_.say(filled(tr("Highlighted: %s.  C - comment, Del - remove"), {color_name(color)}));
}

void Reader::choose_color() {
    const auto note = note_here();
    const std::string now = note ? note->value("color", "") : "";
    if (const auto color = app_.ask_color(now.empty() ? app_.settings.highlight : now)) highlight(*color);
}

// The comment under the cursor, or on the selected text, or on the paragraph.
void Reader::comment() {
    if (const auto note = note_here()) {
        app_.edit_note(id_, *note, tr("Comment"));
    } else if (anchor_) {
        const auto [start, end] = selection();
        if (app_.edit_note(id_, new_highlight(text_, start, end, app_.settings.highlight, ""), tr("Comment on the selected text"))) {
            anchor_.reset();
        }
    } else {
        return comment_on_paragraph();
    }
    notes_.load();
}

void Reader::comment_on_paragraph() {
    const Place start{cursor_->chapter, cursor_->block, 0};
    const Place end{start.chapter, start.block, static_cast<int>(source(start).size())};
    if (app_.edit_note(id_, new_highlight(text_, start, end, "", ""), tr("Comment on the paragraph"))) {
        app_.say(tr("The comment is saved: * in the margin"));
    }
    notes_.load();
}

void Reader::delete_note() {
    const auto note = note_here();
    if (!note) return;
    const std::string comment = note->value("comment", "");
    if (!comment.empty() && !ui_.confirm(tr("Delete the note"), tr("Delete the highlight and its comment?") + "\n\n" + clipped(comment, 200), false)) {
        return;
    }
    notes_.drop(*note);
    app_.say(tr("The note is deleted"));
}

// Puts a bookmark at the cursor or at the top of the page, or takes away the one that is there.
void Reader::bookmark() {
    Place place = cursor_ ? cursor_->place() : top_place();
    std::optional<Json> old;
    if (cursor_) {
        for (const BookNotes::Shown& s : notes_.bookmarks(place.chapter, place.block)) {
            if (s.start == place.start && !old) old = notes_.all()[s.note];
        }
    } else {
        const auto [first, end] = shown_lines();
        for (int i = first; i < end && !old; ++i) {
            const PageLine& line = lines_[static_cast<std::size_t>(i)];
            if (line.kind == LineKind::blank) continue;
            for (const BookNotes::Shown& s : notes_.bookmarks(line.chapter, line.block)) {
                if (((line.start <= s.start && s.start < line.end) || s.start == line.start) && !old) old = notes_.all()[s.note];
            }
        }
    }
    if (old) {
        const std::string name = old->value("name", "");
        if (ui_.confirm(tr("Bookmark"), tr("Remove the bookmark?") + (name.empty() ? "" : "\n" + name))) {
            notes_.drop(*old);
            app_.say(tr("The bookmark is removed"));
        }
        return;
    }
    if (place.chapter < 0) {                // the page with the title
        if (text_.parts().empty()) return;
        place = {text_.parts().front().chapter, text_.parts().front().block, 0};
    }
    if (app_.edit_note(id_, new_bookmark(text_, place, ""), tr("Bookmark"))) app_.say(tr("The bookmark is saved.  L - all notes"));
    notes_.load();
}

void Reader::copy(bool with_source) {
    const std::string text = selected_text();
    std::string out = text;
    if (with_source) {
        const std::string about = book_.author + (book_.author.empty() || book_.title.empty() ? "" : ", ") + book_.title;
        if (!about.empty()) out = "\u201c" + text + "\u201d\n\u2014 " + printable(about);
    }
    if (ui_.copy(out)) {
        app_.say(filled(tr("Copied: %s"), {clipped(one_line(text), 40)}));
    } else {
        app_.say(tr("The clipboard cannot be used"), true);
    }
}

// Translates the selected text or the word at the cursor; without a cursor asks for a word.
void Reader::look_up() {
    const auto card = app_.library.get(id_);
    const std::string lang = card ? card_text(*card, "lang") : "";
    if (!cursor_) return translate(app_, "", lang);
    const Word last = std::max(anchor_.value_or(*cursor_), *cursor_);
    std::optional<int> row;
    for (const OnScreen& s : on_screen_) {
        if (s.line->chapter == last.chapter && s.line->block == last.block && s.line->start <= last.start && last.start < s.line->end) row = s.y;
    }
    translate(app_, selected_text(), lang, row);
}

// ---------------------------------------------------------------- links
std::vector<Reader::Reference> Reader::links_on(const PageLine& line) const {
    std::vector<Reference> out;
    const auto found = book_.links.find({line.chapter, line.block});
    if (found == book_.links.end() || line.kind == LineKind::blank || line.kind == LineKind::separator) return out;
    const int size = static_cast<int>(line.source.size());
    for (const Link& l : found->second) {
        if (l.start < 0 || l.end <= l.start || l.end > size || l.start >= line.end || l.end <= line.start) continue;
        out.push_back({to_utf8(line.source.substr(static_cast<std::size_t>(l.start), static_cast<std::size_t>(l.end - l.start))), &l,
                       {line.chapter, line.block, l.start}});
    }
    return out;
}

std::optional<Reader::Reference> Reader::link_at(const Word& word) const {
    PageLine line;
    line.source = source(word.place());
    line.start = word.start;
    line.end = word.end;
    line.chapter = word.chapter;
    line.block = word.block;
    const auto found = links_on(line);
    return found.empty() ? std::nullopt : std::optional(found.front());
}

// A footnote opens in a window; a link to a chapter, or from a footnote back to the text, turns the pages.
void Reader::follow(const Reference& r) {
    if (!r.link->address.empty()) {
        const std::string address = printable(r.link->address);
        if (ui_.ask(tr("Address of a site"), address, {to_translate("&Copy"), to_translate("C&lose")}) == 0) {
            app_.say(ui_.copy(address) ? tr("Copied") : tr("The clipboard cannot be used"));
        }
        return;
    }
    const Place to = r.link->place;
    const Text* there = text_.find(to.chapter, to.block);
    if (!there) return app_.say(tr("This link leads nowhere"), true);
    const Text text = from_utf8(r.text);
    if (strip(TextView(text), U"[]").size() > 6 || to < r.source) return jump(to);
    std::string note;
    for (const std::string& p : note_text(book_, to)) note += (note.empty() ? "" : "\n\n") + p;
    if (ui_.view_text(filled(tr("Footnote %s"), {printable(r.text)}), printable(note), tr("G - go to it, Esc - close"), "g")) jump(to);
}

// ---------------------------------------------------------------- the mouse
std::optional<Reader::Hit> Reader::hit(int x, int y) const {
    for (const OnScreen& s : on_screen_) {
        if (s.y != y || x < s.x || x >= s.x + page_width_) continue;
        const int at = x - s.x;
        std::optional<Hit> best;
        int nearest = 0;
        for (const Word& w : words_on(*s.line)) {
            const int from = column_of(*s.line, w.start), end = std::min(w.end, s.line->end);
            const int to = from + columns_of(s.line->source.substr(static_cast<std::size_t>(w.start), static_cast<std::size_t>(end - w.start)));
            const int far = from <= at && at < to ? 0 : at < from ? from - at : at - to + 1;
            if (!best || far < nearest) best = Hit{w, far == 0}, nearest = far;
        }
        return best;
    }
    return std::nullopt;
}

void Reader::on_mouse(const Event& e) {
    const int x = e.mouse.x, w = ui_.width();
    const auto next = [&] {
        if (page_ + step() < page_count()) turn(page_ + step());
    };
    if (const int wheel = Ui::wheel(e)) {
        if (wheel > 0) return next();
        return turn(page_ - step());
    }
    if (e.mouse.button != 0) return;
    const auto here = hit(x, e.mouse.y);
    if (Ui::clicked(e)) {
        press_ = Press{x, e.mouse.y, here};
        return;
    }
    if (!press_) return;
    if (e.mouse.moved) {                    // dragging selects
        if (std::pair(x, e.mouse.y) == std::pair(press_->x, press_->y) && !press_->dragged) return;
        press_->dragged = true;
        if (press_->hit && here) anchor_ = press_->hit->word, cursor_ = here->word;
        return;
    }
    const bool dragged = press_->dragged;
    press_.reset();
    if (dragged || !here) {
        if (dragged || cursor_) return;
    } else if (here->exact || cursor_) {
        if (const auto link = here->exact ? link_at(here->word) : std::nullopt) return follow(*link);
        if (cursor_ || notes_.under(here->word.place())) {
            cursor_ = here->word;
            anchor_.reset();
            return;
        }
    }
    if (x < w / 3) {
        turn(page_ - step());
    } else if (x > w * 2 / 3) {
        next();
    } else if (here) {
        cursor_ = here->word;
        anchor_.reset();
    }
}

}  // namespace dorli
