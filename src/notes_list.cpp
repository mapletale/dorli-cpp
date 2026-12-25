#include "notes_list.h"

#include <algorithm>
#include <tuple>

#include "notes.h"
#include "reader.h"
#include "times.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

std::string one_line(const std::string& text) { return printable(to_utf8(join(split_words(from_utf8(text)), U" "))); }

int percent_of(const Json& note) {
    const auto found = note.find("percent");
    return found != note.end() && found->is_number() ? static_cast<int>(std::clamp(found->get<double>(), 0.0, 100.0)) : 0;
}

}  // namespace

NotesList::NotesList(App& app, std::string id, BookNotes* open) : app_(app), id_(std::move(id)), open_(open) { load(); }

void NotesList::load() {
    if (open_) open_->load();
    view_.clear();
    items_.clear();
    cards_.clear();
    std::vector<std::string> ids;
    if (id_.empty()) {
        for (const Row* r : app_.library.find("", Order::author)) {
            if (r->notes) ids.push_back(r->id);
        }
    } else {
        ids.push_back(id_);
    }
    for (const std::string& id : ids) {
        const auto card = app_.library.get(id);
        if (!card) continue;
        // As in the book; those that have lost their places are in the end.
        std::vector<std::pair<std::tuple<bool, Place>, Json>> found;
        for (Json& n : notes_of(*card)) {
            const std::vector<Range> places = open_ ? open_->places(n) : std::vector<Range>();
            found.emplace_back(std::tuple(lost(n), places.empty() ? first_place(n) : places[0].place()), std::move(n));
        }
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (auto& [place, note] : found) items_.emplace_back(id, std::move(note));
        cards_[id] = *card;
    }
    filter();
}

void NotesList::filter() {
    const std::string word = fold(query_);
    view_.clear();
    for (const App::BookNote& item : items_) {
        const Json& n = item.second;
        if (!matches(n, kind_)) continue;
        const std::string all = quote_of(n) + "\n" + caption_of(n) + "\n" + n.value("chapter", "") + "\n" + field_of(item.first, "title");
        if (word.empty() || fold(all).find(word) != std::string::npos) view_.push_back(&item);
    }
    at_ = std::clamp(at_, 0, std::max(0, static_cast<int>(view_.size()) - 1));
}

bool NotesList::matches(const Json& note, const std::string& kind) const {
    if (kind == "bookmark") return is_bookmark(note);
    if (kind == "comment") return !note.value("comment", "").empty();
    return kind.empty() || note.value("color", "") == kind;
}

std::vector<std::pair<std::string, std::string>> NotesList::kinds() const {
    std::vector<std::pair<std::string, std::string>> out = {{"", tr("All")}, {"bookmark", tr("Bookmarks")}, {"comment", tr("Comments")}};
    for (const char* c : note_colors) {
        if (std::any_of(items_.begin(), items_.end(), [&](const App::BookNote& i) { return i.second.value("color", "") == c; })) {
            out.emplace_back(c, color_name(c));
        }
    }
    return out;
}

bool NotesList::lost(const Json& note) const { return open_ && open_->places(note).empty(); }

// ---------------------------------------------------------------- the keys
std::optional<App::BookNote> NotesList::run() {
    Ui& ui = app_.ui;
    const Ui::Under under(ui, [this] { draw(); });
    while (true) {
        ui.draw_background();
        ui.show();
        const Event e = ui.read();
        app_.forget_said();
        const int last = std::max(0, static_cast<int>(view_.size()) - 1);
        if (e.type == Event::Type::mouse) {
            if (auto chosen = on_mouse(e)) return chosen;
        } else if (e.type == Event::Type::paste) {
            query_ += one_line(e.text);
            filter();
        } else if (e.is("Esc") && !query_.empty()) {
            query_.clear();
            filter();
        } else if (e.is("Esc") || e.is("F10") || e.is("C-q") || e.is("M-x")) {
            return std::nullopt;
        } else if (e.is("Up") || e.is("Down")) {
            at_ = std::clamp(at_ + (e.is("Down") ? 1 : -1), 0, last);
        } else if (e.is("PgUp") || e.is("PgDn")) {
            at_ = std::clamp(at_ + (e.is("PgDn") ? rows_ : -rows_), 0, last);
        } else if (e.is("Home") || e.is("End")) {
            at_ = e.is("Home") ? 0 : last;
        } else if (e.is("Tab") || e.is("S-Tab")) {
            const auto all = kinds();
            const auto now = std::find_if(all.begin(), all.end(), [&](const auto& k) { return k.first == kind_; });
            const std::size_t i = now == all.end() ? 0 : static_cast<std::size_t>(now - all.begin());
            kind_ = all[(i + (e.is("Tab") ? 1 : all.size() - 1)) % all.size()].first;
            filter();
        } else if (e.is("Backspace")) {
            query_.erase(prev_char(query_, query_.size()));
            filter();
        } else if (e.is("F1")) {
            app_.show_help();
        } else if (e.is("F2")) {
            std::vector<App::BookNote> chosen;
            for (const App::BookNote* i : view_) chosen.push_back(*i);
            std::vector<std::string> ids;
            for (const auto& c : cards_) ids.push_back(c.first);
            app_.export_notes(ids, &chosen);
        } else if (e.type == Event::Type::key && e.typed) {
            query_ += e.text;
            filter();
        } else if (e.is("F3")) {
            const std::string id = !id_.empty() ? id_ : view_.empty() ? "" : selected().first;
            if (!id.empty()) app_.edit_field(id, "note");
            load();
        } else if (view_.empty()) {
            continue;
        } else if (e.is("Enter")) {
            return selected();
        } else if (e.is("F4")) {
            const App::BookNote item = selected();
            app_.edit_note(item.first, item.second, is_bookmark(item.second) ? tr("Bookmark") : tr("Comment"));
            load();
        } else if (e.is("F6")) {
            recolor();
        } else if (e.is("Del") || e.is("F8")) {
            remove();
        }
    }
}

std::optional<App::BookNote> NotesList::on_mouse(const Event& e) {
    if (const int wheel = Ui::wheel(e)) at_ = std::clamp(at_ + wheel, 0, std::max(0, static_cast<int>(view_.size()) - 1));
    const int row = top_ + e.mouse.y - 2;
    if (!Ui::clicked(e) || e.mouse.y < 2 || e.mouse.y >= 2 + rows_ || row >= static_cast<int>(view_.size())) return std::nullopt;
    if (row == at_) return selected();      // the second click opens it
    at_ = row;
    return std::nullopt;
}

void NotesList::recolor() {
    const App::BookNote item = selected();
    if (is_bookmark(item.second)) return;
    const auto color = app_.ask_color(item.second.value("color", ""));
    if (!color) return;
    app_.library.update(item.first, [&](Json& card) {
        const Json* now = find_note(card, item.second["id"]);
        if (!now) return false;
        Json note = *now;
        note["color"] = *color;
        note["changed"] = utc_now();
        put_note(card, note);
        return true;
    });
    load();
}

void NotesList::remove() {
    const App::BookNote item = selected();
    const std::string mine = caption_of(item.second);
    const std::string what = clipped(one_line(mine.empty() ? quote_of(item.second) : mine), 150);
    if (!app_.ui.confirm(tr("Delete the note"), tr("Delete this note?") + "\n\n" + what, false)) return;
    app_.library.update(item.first, [&](Json& card) { return drop_note(card, item.second["id"]); });
    load();
}

// ---------------------------------------------------------------- drawing
std::string NotesList::field_of(const std::string& id, const char* field) const {
    const auto card = cards_.find(id);
    return card == cards_.end() ? "" : card_text(card->second, field);
}

void NotesList::draw() {
    Ui& ui = app_.ui;
    const int w = ui.width(), h = ui.height();
    ui.screen.clear(ui.palette[Role::text]);
    ui.fill(0, 0, w, Role::status);
    const std::string title = id_.empty() ? tr("Notes of all the books") : filled(tr("Notes: %s"), {printable(field_of(id_, "title"))});
    const std::string count = " " + std::to_string(view_.size()) + " / " + std::to_string(items_.size()) + " ";
    ui.put(1, 0, shortened(title, w - static_cast<int>(count.size()) - 2), Role::status_strong, w - static_cast<int>(count.size()) - 2);
    ui.put(w - static_cast<int>(count.size()), 0, count, Role::status);
    ui.fill(0, 1, w, Role::columns);
    int x = 1;
    for (const auto& [kind, name] : kinds()) x += ui.put(x, 1, " " + name + " ", kind == kind_ ? Role::sorted : Role::columns, w - x) + 1;
    const int extra = std::clamp((h - 3) / 2, 0, 12), total = static_cast<int>(view_.size());
    rows_ = std::max(1, h - 3 - extra);
    top_ = std::clamp(top_, std::max(0, at_ - rows_ + 1), std::max(0, at_));
    top_ = std::min(top_, std::max(0, total - rows_));
    for (int i = 0; i < rows_ && top_ + i < total; ++i) draw_row(2 + i, *view_[static_cast<std::size_t>(top_ + i)], top_ + i == at_);
    if (total > rows_) ui.scroll_bar(w - 1, 2, rows_, top_, total);
    if (view_.empty()) {
        ui.put(3, 3, items_.empty() ? tr("There are no notes yet.") : tr("Nothing matches the filter. Esc clears it."), Role::text, w - 4);
        if (items_.empty()) {
            const auto lines = wrapped(tr("In a book: Enter shows the cursor, 1-6 highlight, C comments, B adds a bookmark."), std::max(10, w - 6));
            for (std::size_t i = 0; i < lines.size() && static_cast<int>(i) < rows_ - 2; ++i) {
                ui.put(3, 4 + static_cast<int>(i), lines[i], Role::dim, w - 4);
            }
        }
    }
    draw_preview(2 + rows_, h - 1);
    ui.fill(0, h - 1, w, Role::status);
    if (!app_.said().empty()) {
        ui.put(0, h - 1, " " + app_.said() + " ", Role::status_filter, w);
    } else if (!query_.empty()) {
        ui.put(1, h - 1, tr("Filter: ") + query_ + "_", Role::status_filter, w - 2);
    } else {
        ui.put(0, h - 1, tr(" Enter go  Tab kind  F2 export  F3 on the book  F4 edit  F6 color  Del delete"), Role::status, w);
    }
}

void NotesList::draw_row(int y, const App::BookNote& item, bool selected) {
    Ui& ui = app_.ui;
    const Json& note = item.second;
    const int w = ui.width();
    const Role role = selected ? Role::selected : Role::text, dim = selected ? Role::selected : Role::dim;
    ui.fill(0, y, w, role);
    const std::string color = note.value("color", "");
    if (is_bookmark(note)) {
        ui.put(1, y, " > ", role);
    } else if (!color.empty()) {
        ui.put(1, y, " " + std::to_string(color_index(color) + 1) + " ", ui.palette.highlight(color));
    }
    if (!note.value("comment", "").empty()) ui.put(4, y, "*", role);
    const std::string percent = std::to_string(percent_of(note)) + "%";
    if (lost(note)) {
        ui.put(6, y, tr("lost"), dim, 5);
    } else {
        ui.put(10 - static_cast<int>(percent.size()), y, percent, dim);
    }
    int x = 12;
    if (id_.empty()) {
        const int room = std::min(28, w / 4);
        ui.put(x, y, shortened(printable(field_of(item.first, "title")), room), dim, room);
        x += room + 1;
    }
    const std::string mine = one_line(caption_of(note)), text = one_line(quote_of(note));
    const int room = w - x - 1;
    if (room <= 0) return;
    if (mine.empty()) {
        ui.put(x, y, text, role, room);
        return;
    }
    const int used = ui.put(x, y, clipped(mine, std::max(8, room * 3 / 5)), role, room) + 2;
    if (used < room) ui.put(x + used, y, text, dim, room - used);
}

// The whole text of the selected note, and the comment on the book.
void NotesList::draw_preview(int y, int end) {
    Ui& ui = app_.ui;
    const int w = ui.width(), room = end - y - 1;
    if (room < 0) return;
    ui.put(0, y, repeated("─", w), Role::dim, w);
    std::vector<std::pair<std::string, Role>> lines;
    std::string id = id_;
    if (!view_.empty()) {
        const auto& [book, note] = selected();
        id = book;
        const std::string mine = printable(caption_of(note)), date = note.value("created", "").substr(0, 10);
        lines.emplace_back(printable(note.value("chapter", "")) + "  " + date, Role::dim);
        if (!mine.empty()) {
            for (const std::string& l : wrapped(mine, std::max(4, w - 5))) {
                if (static_cast<int>(lines.size()) <= std::max(5, room / 2)) lines.emplace_back(l, Role::link);
            }
        }
        for (const std::string& l : wrapped(printable(quote_of(note)), std::max(4, w - 5))) lines.emplace_back(l, Role::text);
    }
    if (const std::string about = one_line(field_of(id, "note")); !about.empty()) {
        if (static_cast<int>(lines.size()) >= room) lines.resize(static_cast<std::size_t>(std::max(0, room - 1)));
        lines.emplace_back(tr("On the whole book:") + " " + about, Role::dim);
    }
    for (int i = 0; i < std::min(room, static_cast<int>(lines.size())); ++i) {
        ui.put(2, y + 1 + i, lines[static_cast<std::size_t>(i)].first, lines[static_cast<std::size_t>(i)].second, w - 4);
    }
}

}  // namespace dorli
