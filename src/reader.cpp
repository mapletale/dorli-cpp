#include "reader.h"

#include <algorithm>
#include <cstdlib>

#include "help.h"
#include "notes_list.h"
#include "times.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr int narrowest = 36;           // page of two side by side
constexpr int gap = 6;                  // between them
constexpr std::chrono::seconds quiet{2};

// The key as the reader knows it: the letters work in the Russian layout too.
std::string key_of(const Event& e) {
    if (e.type != Event::Type::key || !e.typed || e.text.empty()) return e.type == Event::Type::key ? e.text : "";
    if (next_char(e.text, 0) != e.text.size()) return e.text;
    std::string out;
    append_utf8(out, to_latin(decode(e.text, 0).value));
    return out;
}

bool is_one_of(const std::string& key, std::initializer_list<const char*> keys) {
    return std::any_of(keys.begin(), keys.end(), [&](const char* k) { return key == k; });
}

// For the search: the case, "ё" and the kinds of spaces do not matter. Every character stays at its place.
char32_t folded(char32_t c) {
    if (c < 0x80) return ascii_lower(c);
    if (c >= 0x430 && c <= 0x44F) return c;
    if (c >= 0x410 && c <= 0x42F) return c + 32;
    if (c == 0x401 || c == 0x451) return 0x435;
    if (c == 0xA0 || c == 0x202F) return U' ';
    const Text small = lower(TextView(&c, 1));
    return small.size() == 1 ? small[0] : c;
}

Text folded(TextView text) {
    Text out(text);
    for (char32_t& c : out) c = folded(c);
    return out;
}

Role role_of(LineKind kind) {
    switch (kind) {
        case LineKind::heading:
        case LineKind::title: return Role::head;
        case LineKind::author:
        case LineKind::separator: return Role::dim;
        default: return Role::text;
    }
}

}  // namespace

// ---------------------------------------------------------------- notes
BookNotes::BookNotes(Library& library, std::string id, const BookText& text)
    : library_(library), id_(std::move(id)), text_(text) {
    load();
}

void BookNotes::load() {
    all_ = notes_of(library_.get(id_).value_or(Json::object()));
    highlights_.clear();
    bookmarks_.clear();
    for (std::size_t i = 0; i < all_.size(); ++i) {
        for (const Range& r : places(all_[i])) {
            (is_bookmark(all_[i]) ? bookmarks_ : highlights_)[{r.chapter, r.block}].push_back({r.start, r.end, i});
        }
    }
}

const BookNotes::Marks& BookNotes::marks(const Map& map, int chapter, int block) {
    static const Marks none;
    const auto found = map.find({chapter, block});
    return found == map.end() ? none : found->second;
}

const std::vector<Range>& BookNotes::places(const Json& note) {
    const std::string id = note["id"];
    const auto found = places_.find(id);
    return found != places_.end() ? found->second : places_[id] = places_of(text_, note);
}

const Json* BookNotes::under(const Place& place) const {
    const Shown* best = nullptr;
    for (const Shown& s : highlights(place.chapter, place.block)) {
        if (s.start <= place.start && place.start < s.end && (!best || s.end - s.start < best->end - best->start)) best = &s;
    }
    return best ? &all_[best->note] : nullptr;
}

void BookNotes::save(const Json& note) {
    library_.update(id_, [&](Json& card) {
        put_note(card, note);
        return true;
    });
    load();
}

void BookNotes::drop(const Json& note) {
    library_.update(id_, [&](Json& card) { return drop_note(card, note["id"]); });
    load();
}

// ---------------------------------------------------------------- pages
Reader::Reader(App& app, std::string id, const Book& book, const Json& position, const std::optional<Json>& note)
    : app_(app), ui_(app.ui), id_(id), book_(book), text_(book), author_(from_utf8(book.author)), title_(from_utf8(book.title)),
      notes_(app.library, std::move(id), text_), note_(note) {
    if (!position.is_object()) return;
    const auto found = find_range(text_, position);
    lost_ = !found;
    if (found) place_ = found->place();
}

void Reader::lay_out_again() {
    const int w = ui_.width(), h = ui_.height(), wanted = app_.settings.page_width;
    const std::string& mode = app_.settings.pages;
    two_ = (mode == "2" && w >= 46) || (mode != "1" && mode != "2" && w >= 2 * narrowest + 14);
    page_width_ = std::max(10, two_ ? std::min(wanted, (w - 14) / 2) : std::min(wanted + 6, w - 6));
    page_height_ = std::max(3, h - 4);
    const bool justify = app_.settings.justify;
    if (page_width_ != laid_width_ || page_height_ != laid_height_ || justify != laid_justified_ || pages_.empty()) {
        if (page_width_ != laid_width_ || justify != laid_justified_ || lines_.empty()) {
            on_screen_.clear();
            lines_ = lay_out(book_, text_, author_, title_, page_width_, justify);
        }
        pages_ = paginate(lines_, page_height_);
        laid_width_ = page_width_;
        laid_height_ = page_height_;
        laid_justified_ = justify;
        // place_ is not changed, so the old size of the window brings the same page back.
        page_ = page_of(cursor_ ? cursor_->place() : place_);
    }
    align();
}

void Reader::align() {
    if (two_) page_ -= page_ % 2;
    page_ = std::clamp(page_, 0, page_count() - 1);
}

std::pair<int, int> Reader::shown_lines() const {
    const int last = std::min(page_ + (two_ ? 1 : 0), page_count() - 1);
    return {pages_[static_cast<std::size_t>(page_)].first, pages_[static_cast<std::size_t>(last)].end};
}

// The last line that begins at this place or before it.
std::size_t Reader::line_of(const Place& place) const {
    const auto after = std::upper_bound(lines_.begin(), lines_.end(), place, [](const Place& p, const PageLine& l) { return p < l.place(); });
    return after == lines_.begin() ? 0 : static_cast<std::size_t>(after - lines_.begin() - 1);
}

int Reader::page_of(const Place& place) const {
    const int line = static_cast<int>(line_of(place));
    const auto after = std::upper_bound(pages_.begin(), pages_.end(), line, [](int l, const PageRange& p) { return l < p.first; });
    return std::max(0, static_cast<int>(after - pages_.begin()) - 1);
}

Place Reader::top_place() const {
    const auto [first, end] = shown_lines();
    for (int i = first; i < end; ++i) {
        const PageLine& l = lines_[static_cast<std::size_t>(i)];
        if (l.kind != LineKind::blank) return l.place();
    }
    return place_;
}

double Reader::percent() const {
    const int n = page_count();
    return page_ + step() >= n ? 100.0 : page_ * 100.0 / (n - 1);
}

void Reader::turn(int page) {
    const int old = page_;
    page_ = page;
    align();
    if (page_ == old) return;
    place_ = top_place();
    peeking_ = false;
    if (!moved_) ui_.do_later(quiet, [this] { save_place(false); });
    moved_ = true;
}

void Reader::jump(const Place& place, bool remember) {
    const int old = page_;
    const Place was = place_;
    turn(page_of(place));
    if (remember && page_ != old) {
        trail_.push_back(was);
        if (trail_.size() > 100) trail_.erase(trail_.begin());
    }
    if (cursor_) {
        if (const auto word = word_at(place)) cursor_ = word;
        anchor_.reset();
        follow_page();
    }
}

void Reader::go_back() {
    if (trail_.empty()) return app_.say(tr("There is nowhere to go back to"));
    leave_cursor();
    const Place place = trail_.back();
    trail_.pop_back();
    jump(place, false);
}

void Reader::go_to_note(const Json& note) {
    const std::vector<Range> found = notes_.places(note);
    if (found.empty()) {
        ui_.message(tr("Notes"), tr("The place of this note was not found in the text. The note itself is kept."));
        return;
    }
    jump(found[0].place());
    if (is_bookmark(note)) return;
    cursor_ = word_at(found[0].place());
    anchor_.reset();
}

// ---------------------------------------------------------------- the place
Json Reader::position() const {
    Json out = make_anchor(text_, place_);
    out["percent"] = one_digit(percent());
    return out;
}

void Reader::save_place(bool leaving) {
    if (peeking_ || (!moved_ && (lost_ || !leaving))) return;
    const Json now = position();
    try {
        app_.library.update(id_, [&](Json& card) {
            card["position"] = now;
            card["opened"] = utc_now();
            return true;
        }, !leaving);
        moved_ = false;
    } catch (const std::exception& e) {
        if (leaving) throw;
        app_.say(e.what(), true);           // it is written again after the next page
        moved_ = false;
    }
}

// ---------------------------------------------------------------- the keys
void Reader::run() {
    const Ui::Under under(ui_, [this] { draw(); });
    const auto leave = [this] {
        ui_.forget_later();
        save_place(true);
    };
    try {
        lay_out_again();
        if (note_) {
            go_to_note(*note_);
            peeking_ = true;
        }
        while (true) {
            if (!ui_.busy()) {
                ui_.draw_background();
                ui_.show();
            }
            const Event e = ui_.read();
            lay_out_again();
            if (e.type == Event::Type::resize) continue;
            app_.forget_said();
            bool go_on = true;
            app_.guarded([&] {
                const std::string key = key_of(e);
                if (e.type == Event::Type::mouse) {
                    on_mouse(e);
                } else if (!key.empty() && !(cursor_ && cursor_key(key))) {
                    go_on = handle(key);
                }
            });
            if (!go_on) break;
            lay_out_again();
            follow_page();
        }
    } catch (...) {                         // the terminal is closed, or something went wrong
        try {
            leave();
        } catch (const std::exception&) {   // the first error is the one to tell
        }
        throw;
    }
    leave();
}

bool Reader::handle(const std::string& k) {
    Settings& set = app_.settings;
    if (is_one_of(k, {"Esc", "q", "Q", "F10", "F3", "C-q", "M-x"})) return false;
    if (is_one_of(k, {"Right", "PgDn", " ", "n", "C-Right", "Down"})) {
        if (page_ + step() < page_count()) turn(page_ + step());
    } else if (is_one_of(k, {"Left", "PgUp", "Backspace", "p", "P", "C-Left", "Up"})) {
        turn(page_ - step());
    } else if (is_one_of(k, {"Home", "C-Home"})) {
        turn(0);
    } else if (is_one_of(k, {"End", "C-End"})) {
        turn(page_count() - 1);
    } else if (is_one_of(k, {"Enter", "v", "V"})) {
        start_cursor();
    } else if (is_one_of(k, {"S-Left", "S-Right", "S-Up", "S-Down", "S-Home", "S-End"})) {
        start_cursor();
        if (cursor_) cursor_key(k);
    } else if (is_one_of(k, {"b", "B", "m", "M"})) {
        bookmark();
    } else if (is_one_of(k, {"l", "L", "F4"})) {
        list_notes();
    } else if (is_one_of(k, {"f", "F"})) {
        footnotes();
    } else if (is_one_of(k, {"u", "U", "M-Left"})) {
        go_back();
    } else if (is_one_of(k, {"Tab", "c", "C", "F9"})) {
        contents();
    } else if (is_one_of(k, {"g", "G", "C-g", "F5"})) {
        go_to();
    } else if (is_one_of(k, {"/", "F7", "C-f"})) {
        find(true);
    } else if (is_one_of(k, {"S-F7", "N", "C-l"})) {
        find(needle_.empty());
    } else if (is_one_of(k, {"t", "T"})) {
        look_up();
    } else if (is_one_of(k, {"j", "J"})) {
        set.justify = !set.justify;
        app_.save_settings();
    } else if (is_one_of(k, {"+", "=", "-", "_"})) {
        const bool more = k == "+" || k == "=";
        set.page_width = std::clamp(set.page_width + (more ? 4 : -4), 24, 120);
        app_.save_settings();
    } else if (is_one_of(k, {"1", "2", "0"})) {
        set.pages = k == "0" ? "auto" : k;
        app_.save_settings();
    } else if (is_one_of(k, {"F1", "h", "H", "?"})) {
        ui_.view_text(tr("Reading mode"), help_about_reading());
    }
    return true;
}

// ---------------------------------------------------------------- commands
void Reader::contents() {
    struct Item {
        Place place;
        std::string title;
    };
    std::vector<Item> found;
    for (const BookText::Part& p : text_.parts()) {
        if (p.block == -1) found.push_back({{p.chapter, p.block, 0}, to_utf8(p.text)});
    }
    if (found.size() <= 3) {        // the whole book may be one chapter: the headings in it are the contents
        for (const BookText::Part& p : text_.parts()) {
            if (p.block < 0 || is_blank(p.text)) continue;
            const Chapter& chapter = book_.chapters[static_cast<std::size_t>(p.chapter)];
            if (chapter.blocks[static_cast<std::size_t>(p.block)].kind == Kind::heading) {
                found.push_back({{p.chapter, p.block, 0}, "  " + to_utf8(p.text)});
            }
        }
        std::sort(found.begin(), found.end(), [](const Item& a, const Item& b) { return a.place < b.place; });
    }
    if (found.empty()) return ui_.message(tr("Contents"), tr("This book has no chapters."));
    const int room = std::clamp(ui_.width() - 16, 10, 70);
    std::vector<Ui::Item> items;
    std::size_t now = 0;
    for (const Item& i : found) {
        const int page = page_of(i.place);
        if (page <= page_ + step() - 1) now = items.size();
        const std::string title = shortened(printable(i.title), room);
        items.push_back({title + repeated(" ", room - text_width(title) + 2) + std::to_string(page + 1)});
    }
    if (const auto i = ui_.choose(tr("Contents"), items, now, tr("Enter - go to chapter, Esc - back"), true)) jump(found[*i].place);
}

void Reader::go_to() {
    const int n = page_count();
    const auto answer = ui_.prompt(tr("Go to page"), filled(tr("Page (1-%d) or percent (50%%):"), {n}), "", 50);
    if (!answer) return;
    std::string text = to_utf8(strip(from_utf8(*answer)));
    std::replace(text.begin(), text.end(), ',', '.');
    const bool percents = text.ends_with("%");
    double value = 0, part = 0.1;
    bool digits = false, fraction = false;
    for (const char c : text) {
        if (c >= '0' && c <= '9') {
            value = fraction ? value + (c - '0') * part : value * 10 + (c - '0');
            if (fraction) part /= 10;
            digits = true;
        } else if (c == '.' && percents && !fraction) {
            fraction = true;
        } else if (c != '%' && c != ' ') {
            return;
        }
    }
    if (!digits) return;
    const double page = percents ? value * (n - 1) / 100 : value - 1;
    const auto i = static_cast<std::size_t>(std::clamp(page, 0.0, n - 1.0));
    jump(lines_.empty() ? place_ : lines_[static_cast<std::size_t>(pages_[i].first)].place());
}

void Reader::find(bool ask) {
    if (ask) {
        const auto text = ui_.prompt(tr("Find"), tr("Text:"), to_utf8(needle_), 56);
        if (!text || is_blank(from_utf8(*text))) return;
        needle_ = folded(from_utf8(*text));
        found_.reset();
    }
    const auto [first, end] = shown_lines();
    const auto line = [&](int i) { return lines_[static_cast<std::size_t>(i)].place(); };
    const bool here = found_ && line(first) <= *found_ && (end >= static_cast<int>(lines_.size()) || *found_ < line(end));
    const Place start = here ? *found_ : top_place();
    const auto& parts = text_.parts();
    const auto look = [&](std::size_t from, std::size_t to, const auto& fits) -> std::optional<Place> {
        for (std::size_t i = from; i < to; ++i) {
            const Text text = folded(parts[i].text);
            for (std::size_t at = text.find(needle_); at != text.npos; at = text.find(needle_, at + needle_.size())) {
                const Place place{parts[i].chapter, parts[i].block, static_cast<int>(at)};
                if (fits(place)) return place;
            }
        }
        return std::nullopt;
    };
    auto next = look(text_.index(start.chapter, start.block), parts.size(),
                     [&](const Place& p) { return p > start || (!here && p == start); });
    const bool again = !next;
    if (again) next = look(0, parts.size(), [](const Place&) { return true; });
    if (!next) return ui_.message(tr("Find"), filled(tr("Not found: %s"), {printable(to_utf8(needle_))}));
    found_ = next;
    jump(*next, ask);
    if (again) app_.say(tr("Search wrapped to the start of the book"));
}

void Reader::list_notes() {
    const auto chosen = NotesList(app_, id_, &notes_).run();
    notes_.load();
    if (chosen) go_to_note(chosen->second);
}

void Reader::footnotes() {
    const auto [first, end] = shown_lines();
    std::vector<Reference> all, found;
    for (int i = first; i < end; ++i) {
        const auto on_line = links_on(lines_[static_cast<std::size_t>(i)]);
        all.insert(all.end(), on_line.begin(), on_line.end());
    }
    // Links from a footnote back to the text are not what is looked for, if there are others.
    std::copy_if(all.begin(), all.end(), std::back_inserter(found),
                 [](const Reference& r) { return !r.link->address.empty() || r.link->place > r.source; });
    if (found.empty()) found = all;
    if (found.empty()) return app_.say(tr("There are no footnotes or links on this page"));
    if (found.size() == 1) return follow(found[0]);
    std::vector<Ui::Item> items;
    for (const Reference& r : found) {
        std::string about = r.link->address;
        if (about.empty()) {
            for (const std::string& p : note_text(book_, r.link->place)) about += (about.empty() ? "" : " ") + p;
        }
        items.push_back({clipped(printable(r.text + "  " + about), std::clamp(ui_.width() - 12, 10, 70))});
    }
    if (const auto i = ui_.choose(tr("Footnotes and links"), items, 0, tr("Enter - open, Esc - back"))) follow(found[*i]);
}

// ---------------------------------------------------------------- drawing
void Reader::draw() {
    lay_out_again();
    const int w = ui_.width(), h = ui_.height();
    ui_.screen.clear(ui_.palette[Role::text]);
    on_screen_.clear();
    ui_.fill(0, 0, w, Role::status);
    std::string head = (book_.author.empty() ? "" : book_.author + " - ") + book_.title;
    const auto [first, end] = shown_lines();
    const std::string chapter = first < end ? text_.title_at(lines_[static_cast<std::size_t>(first)].chapter) : "";
    if (!chapter.empty() && chapter != book_.title) head += "  |  " + chapter;
    ui_.put(1, 0, shortened(printable(head), w - 2), Role::status_strong, w - 2);
    if (two_) {
        const int left = std::max(1, (w - 2 * page_width_ - gap) / 2);
        for (int y = 2; y < 2 + page_height_; ++y) ui_.put(left + page_width_ + gap / 2, y, "│", Role::box);
        draw_page(page_, left);
        if (page_ + 1 < page_count()) draw_page(page_ + 1, left + page_width_ + gap);
    } else {
        draw_page(page_, std::max(1, (w - page_width_) / 2));
    }
    ui_.fill(0, h - 1, w, Role::status);
    draw_status();
}

void Reader::draw_status() {
    const int w = ui_.width(), y = ui_.height() - 1, n = page_count();
    if (!app_.said().empty()) {
        ui_.put(0, y, " " + app_.said() + " ", Role::status_filter, w);
        return;
    }
    const std::string pages = std::to_string(page_ + 1) + (two_ && page_ + 1 < n ? "-" + std::to_string(page_ + 2) : "");
    std::string left = filled(tr(" Page %s of %d  %d%% "), {pages, n, static_cast<int>(percent())});
    std::string hint = tr("<- -> turn  Enter select  Tab contents  L notes  / find  F1 keys ");
    if (cursor_) {
        const auto note = note_here();
        const std::string comment = note ? note->value("comment", "") : "";
        if (anchor_) {
            left = filled(tr(" Words selected: %d "), {split_words(from_utf8(selected_text())).size()});
        } else if (!comment.empty()) {
            left = " * " + shortened(printable(to_utf8(join(split_words(from_utf8(comment)), U" "))), std::max(10, w / 2)) + " ";
        }
        hint = tr("Shift+arrows select  1-6 color  C comment  T translate  Enter menu ");
    }
    ui_.put(0, y, left, Role::status_strong, w);
    const int x = text_width(left) + 2, room = w - x;
    if (room <= 10) return;
    while (text_width(hint) > room && hint.find("  ") != hint.npos) {       // what is less useful goes first
        hint = cursor_ ? hint.substr(0, hint.rfind("  ")) + " " : hint.substr(hint.find("  ") + 2);
    }
    ui_.put(std::max(x, w - text_width(hint)), y, hint, Role::status, room);
}

void Reader::draw_page(int page, int x) {
    const PageRange range = pages_[static_cast<std::size_t>(page)];
    const std::string number = std::to_string(page + 1);
    const int bottom = ui_.height() - 1;
    ui_.put(x + (page_width_ - static_cast<int>(number.size())) / 2, bottom - 1, number, Role::dim);
    int y = 2;
    if (range.first < range.end && lines_[static_cast<std::size_t>(range.first)].chapter == title_page) {
        y += std::max(0, (page_height_ - (range.end - range.first)) / 3);
    }
    for (int i = range.first; i < range.end && y < std::min(2 + page_height_, bottom); ++i, ++y) {
        const PageLine& line = lines_[static_cast<std::size_t>(i)];
        if (line.kind == LineKind::blank) continue;
        const auto words = line.words();
        for (const PageLine::Word& w : words) {
            ui_.put(x + w.x, y, printable(to_utf8(w.text)), role_of(line.kind), page_width_ - w.x);
        }
        if (line.kind == LineKind::separator || line.chapter == title_page) continue;
        on_screen_.push_back({x, y, &line});
        for (const Reference& r : links_on(line)) {
            paint(x, y, words, r.source.start, r.source.start + static_cast<int>(from_utf8(r.text).size()), ui_.palette[Role::link]);
        }
        draw_notes(x, y, line, words);
        if (!needle_.empty()) {             // also what began on the line above
            const int size = static_cast<int>(needle_.size()), from = std::max(0, line.start - size + 1);
            const TextView near = line.source.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(line.end - from + size - 1));
            const Text text = folded(near);
            for (std::size_t at = text.find(needle_); at != text.npos; at = text.find(needle_, at + needle_.size())) {
                paint(x, y, words, from + static_cast<int>(at), from + static_cast<int>(at) + size, ui_.palette[Role::match]);
            }
        }
        if (cursor_) draw_cursor(x, y, line, words);
    }
}

// Highlights, and signs in the margin: > bookmark, * comment, and the number of the colour in a terminal with few colours.
void Reader::draw_notes(int x, int y, const PageLine& line, const std::vector<PageLine::Word>& words) {
    std::string signs;
    for (const BookNotes::Shown& s : notes_.bookmarks(line.chapter, line.block)) {
        if ((line.start <= s.start && s.start < line.end) || s.start == line.start) signs = ">";
    }
    for (const BookNotes::Shown& s : notes_.highlights(line.chapter, line.block)) {
        const Json& note = notes_.all()[s.note];
        const std::string color = note.value("color", "");
        if (!color.empty()) paint(x, y, words, s.start, s.end, ui_.palette.highlight(color));
        const bool begins = line.start <= s.start && s.start < line.end;
        if (!begins && !(y == 2 && s.start <= line.start && line.start < s.end)) continue;
        if (!color.empty() && ui_.palette.colors() < 256 && signs.empty()) signs = std::to_string(color_index(color) + 1);
        if (!note.value("comment", "").empty() && signs.find('*') == signs.npos) signs += "*";
    }
    if (!signs.empty()) ui_.put(x - 2, y, signs.substr(0, 2), Role::mark);
}

void Reader::draw_cursor(int x, int y, const PageLine& line, const std::vector<PageLine::Word>& words) {
    const std::pair here(line.chapter, line.block);
    if (anchor_) {
        const auto [start, end] = selection();
        const std::pair first(start.chapter, start.block), last(end.chapter, end.block);
        if (first <= here && here <= last) {
            paint(x, y, words, here == first ? start.start : 0, here == last ? end.start : static_cast<int>(line.source.size()),
                  ui_.palette[Role::selected]);
        }
    }
    if (std::pair(cursor_->chapter, cursor_->block) != here) return;
    const auto [a, b] = core_of(line.source, cursor_->start, cursor_->end);
    paint(x, y, words, a, b, ui_.palette[Role::cursor]);
}

// Another style for a range of characters, with the spaces inside it.
void Reader::paint(int x, int y, const std::vector<PageLine::Word>& words, int start, int end, Style style) {
    int from = -1, to = -1;
    for (const PageLine::Word& w : words) {
        const int a = std::max(start, w.start), b = std::min(end, w.start + static_cast<int>(w.text.size()));
        if (a >= b) continue;
        const auto columns = [&](int position) { return w.x + columns_of(w.text.substr(0, static_cast<std::size_t>(position - w.start))); };
        if (from < 0) from = columns(a);
        to = columns(b);
    }
    if (from >= 0) ui_.screen.tint(x + from, y, to - from, style);
}

}  // namespace dorli
