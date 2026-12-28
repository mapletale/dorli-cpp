#include "ui.h"

#include <algorithm>

#include "search.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::chrono::milliseconds double_click{500};

std::string lower_text(std::string_view text) { return to_utf8(lower(from_utf8(text))); }

// The same letters for all the layouts: what the key gives in the Latin one.
std::string on_latin_keys(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const CodePoint c = decode(text, i);
        append_utf8(out, to_latin(c.value));
        i += c.size;
    }
    return lower_text(out);
}

int widest(const std::vector<std::string>& lines) {
    int w = 0;
    for (const std::string& l : lines) w = std::max(w, text_width(l));
    return w;
}

std::string base64(std::string_view data) {
    constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < data.size(); i += 3) {
        unsigned group = 0;
        for (std::size_t k = 0; k < 3; ++k) group = group << 8 | (i + k < data.size() ? static_cast<unsigned char>(data[i + k]) : 0U);
        for (std::size_t k = 0; k < 4; ++k) out += i + k <= data.size() ? digits[group >> (18 - 6 * k) & 63] : '=';
    }
    return out;
}

// Keeps the first row shown so that the selected one is on the screen.
int scrolled(int top, int selected, int rows, int total) {
    return std::max({selected - rows + 1, std::min({top, selected, std::max(0, total - rows)}), 0});
}

void drop_last(std::string& text) { text.erase(prev_char(text, text.size())); }

}  // namespace

std::string Label::letter() const {
    return hot == std::string::npos ? "" : text.substr(hot, next_char(text, hot) - hot);
}

Label label_of(std::string_view text) {
    const std::size_t i = text.find('&');
    if (i == text.npos || i + 1 >= text.size()) return {std::string(text)};
    return {std::string(text.substr(0, i)) + std::string(text.substr(i + 1)), i};
}

bool hot_matches(const Event& e, const std::string& letter) {
    if (!e.typed || letter.empty()) return false;
    return lower_text(e.text) == lower_text(letter) || on_latin_keys(e.text) == on_latin_keys(letter);
}

std::string key_name(std::string key) {
    std::string out;
    while (key.size() > 2 && key[1] == '-') {
        out += key[0] == 'C' ? "Ctrl+" : key[0] == 'M' ? "Alt+" : "Shift+";
        key.erase(0, 2);
    }
    return out + (next_char(key, 0) == key.size() ? to_utf8(upper(from_utf8(key))) : key);
}

Ui::Ui(Console& console, Desktop& system, Disk& disk, Path drafts)
    : screen(console.size().first, console.size().second), desktop(system), console_(console), disk_(disk), drafts_(std::move(drafts)) {}

// ---------------------------------------------------------------- drawing
void Ui::draw_background() {
    screen.hide_cursor();
    if (background_) {
        background_();
    } else {
        screen.clear(palette[Role::text]);
    }
    screen.hide_cursor();
}

int Ui::put(int x, int y, std::string_view text, Style style, int max) {
    return std::max(0, screen.put(x, y, text, style, std::clamp(max, 0, std::max(0, width() - x))) - x);
}

int Ui::put_label(int x, int y, const Label& label, Style style, Style hot, int max) {
    const int used = put(x, y, label.text, style, max);
    if (label.hot != std::string::npos) {
        const int at = text_width(std::string_view(label.text).substr(0, label.hot));
        put(x + at, y, label.letter(), hot, max - at);
    }
    return used;
}

void Ui::frame(const Box& b, std::string_view title, Role role, Role border, Role heading) {
    if (b.w < 2 || b.h < 2) return;
    const Style shadow = palette[Role::shadow], line = palette[border];
    for (int i = 1; i < b.h; ++i) screen.tint(b.x + b.w, b.y + i, 2, shadow);
    screen.tint(b.x + 2, b.y + b.h, b.w, shadow);
    const Border& l = palette.border;
    for (int i = 0; i < b.h; ++i) {
        const bool top = i == 0, bottom = i == b.h - 1;
        screen.fill(b.x + 1, b.y + i, b.w - 2, top || bottom ? line : palette[role], top || bottom ? l.across : " ");
        put(b.x, b.y + i, top ? l.top_left : bottom ? l.bottom_left : l.down, line);
        put(b.x + b.w - 1, b.y + i, top ? l.top_right : bottom ? l.bottom_right : l.down, line);
    }
    if (!title.empty()) {
        const std::string text = clipped(" " + std::string(title) + " ", b.w - 4);
        put(b.x + (b.w - text_width(text)) / 2, b.y, text, heading);
    }
}

void Ui::scroll_bar(int x, int y, int h, int top, int total) {
    if (total <= h || h < 2) return;
    const int thumb = std::max(1, static_cast<int>(static_cast<long long>(h) * h / total));
    const int at = static_cast<int>(static_cast<long long>(h - thumb) * top / std::max(1, total - h));
    for (int i = 0; i < h; ++i) put(x, y + i, at <= i && i < at + thumb ? "█" : "░", Role::dialog_border);
}

void Ui::put_line(int x, int y, const Line& line, int w, bool selected, std::string_view filter, std::string_view chosen) {
    for (const Run& r : line) {
        if (r.x >= w) continue;
        Style style = palette[r.role];
        const bool link = !r.query.empty();
        if (link && r.query == chosen) {
            style = palette[Role::selected];
        } else if (selected) {
            style = palette[Role::selected];
            style.underline = style.underline || link;
        } else if (link && filter.find(r.query) != filter.npos) {
            style = palette[Role::match];
        }
        put(x + r.x, y, r.text, style, w - r.x);
    }
}

Ui::Box Ui::centered(int w, int h) const {
    w = std::max(0, std::min(w, width() - 2));
    h = std::max(0, std::min(h, height() - 2));
    return {(width() - w) / 2, (height() - h) / 2, w, h};
}

void Ui::show() {
    if (!busy()) console_.write(screen.update());
}

// ---------------------------------------------------------------- events
std::optional<Event> Ui::next(int timeout) {
    if (!pushed_.empty()) {
        Event e = std::move(pushed_.front());
        pushed_.erase(pushed_.begin());
        return e;
    }
    while (true) {
        const int patience = draft_ ? draft_->patience() : -1;
        int wait = patience < 0 ? timeout : timeout < 0 ? patience : std::min(patience, timeout);
        if (later_) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(later_->time - std::chrono::steady_clock::now());
            const int rest = std::max(0, static_cast<int>(left.count()));
            wait = wait < 0 ? rest : std::min(rest, wait);
        }
        auto e = console_.read(wait);
        if (draft_) {
            const std::string before = draft_->problem();
            draft_->tick();
            if (!e && timeout < 0 && draft_->problem() != before) return Event::of(Event::Type::resize);      // the window tells about it
        }
        if (later_ && std::chrono::steady_clock::now() >= later_->time) std::exchange(later_, std::nullopt)->work();
        if (!e) {
            if (timeout < 0) continue;
            return std::nullopt;
        }
        if (e->type == Event::Type::closed) throw Closed{};
        if (e->type == Event::Type::resize) {
            const auto [w, h] = console_.size();
            screen.resize(w, h);
        }
        return e;
    }
}

Event Ui::read() { return *next(-1); }
std::optional<Event> Ui::poll() { return next(0); }

int Ui::wheel(const Event& e) {
    if (e.type != Event::Type::mouse || !e.mouse.pressed) return 0;
    return e.mouse.button == 64 ? -3 : e.mouse.button == 65 ? 3 : 0;
}

bool Ui::is_double(const std::string& place) {
    const auto now = std::chrono::steady_clock::now();
    const bool yes = place == clicked_place_ && now - clicked_ < double_click;
    clicked_ = now;
    clicked_place_ = yes ? "" : place;
    return yes;
}

bool Ui::copy(const std::string& text) {
    if (desktop.copy(text)) return true;
    // The terminal itself can do it, over ssh too; it does not tell whether it has.
    if (text.size() > 74000) return false;
    std::string sequence = "\x1b]52;c;" + base64(text) + "\x07";
    if (!environment("TMUX").empty()) sequence = "\x1bPtmux;\x1b" + sequence + "\x1b\\";
    console_.write(sequence);
    return true;
}

// ---------------------------------------------------------------- questions
void Ui::message(const std::string& title, const std::string& text, bool error) {
    const Role role = error ? Role::error : Role::dialog;
    while (true) {
        const auto lines = wrapped(text, std::max(10, std::min(60, width() - 8)));
        draw_background();
        const Box b = centered(std::max({widest(lines), text_width(title) + 4, 20}) + 6, static_cast<int>(lines.size()) + 4);
        frame(b, title, role, error ? role : Role::dialog_border, error ? role : Role::dialog_title);
        const int rows = b.h >= static_cast<int>(lines.size()) + 4 ? b.h - 4 : b.h - 3;       // no empty line if it is tight
        for (int i = 0; i < std::min(rows, static_cast<int>(lines.size())); ++i) {
            put(b.x + 3, b.y + 1 + i, lines[static_cast<std::size_t>(i)], role, b.w - 6);
        }
        put(b.x + (b.w - 6) / 2, b.y + b.h - 2, "[ OK ]", Role::button_selected, b.w - 2);
        show();
        const Event e = read();
        if (e.is("Enter") || e.is("Esc") || e.is(" ") || clicked(e)) return;
    }
}

int Ui::ask(const std::string& title, const std::string& text, const std::vector<const char*>& buttons, int selected) {
    std::vector<Label> labels;
    for (const char* b : buttons) labels.push_back(label_of(tr(b)));
    const int count = static_cast<int>(buttons.size());
    while (true) {
        // In a narrow window the buttons get smaller: "[ Yes ]", "[Yes]", "[Y]".
        std::vector<std::string> shown;
        int gap = 2, before = 2, total = 0;
        bool letters = false;
        for (int form = 0; form < 3; ++form) {
            shown.clear();
            gap = before = form == 0 ? 2 : 1;
            letters = form == 2;
            total = gap * (count - 1);
            for (const Label& l : labels) {
                shown.push_back(form == 0 ? "[ " + l.text + " ]" : "[" + (letters ? l.letter() : l.text) + "]");
                total += text_width(shown.back());
            }
            if (total <= width() - 4) break;
        }
        const auto lines = wrapped(text, std::max(10, std::min(60, width() - 8)));
        draw_background();
        const Box b = centered(std::max({widest(lines), total, text_width(title) + 4}) + 6, static_cast<int>(lines.size()) + 4);
        frame(b, title);
        const int rows = b.h >= static_cast<int>(lines.size()) + 4 ? b.h - 4 : b.h - 3;
        for (int i = 0; i < std::min(rows, static_cast<int>(lines.size())); ++i) {
            put(b.x + 3, b.y + 1 + i, lines[static_cast<std::size_t>(i)], Role::dialog, b.w - 6);
        }
        std::vector<std::pair<int, int>> places;
        int x = b.x + (b.w - total) / 2;
        const int y = b.y + b.h - 2;
        for (int i = 0; i < count; ++i) {
            const auto n = static_cast<std::size_t>(i);
            const bool active = i == selected;
            const int w = put(x, y, shown[n], active ? Role::button_selected : Role::button);
            Style hot = palette[active ? Role::button_selected : Role::dialog_hot];
            hot.underline = true;
            if (labels[n].hot != std::string::npos) {
                const int at = letters ? 0 : text_width(std::string_view(labels[n].text).substr(0, labels[n].hot));
                put(x + before + at, y, labels[n].letter(), hot);
            }
            places.emplace_back(x, x + w);
            x += w + gap;
        }
        show();
        const Event e = read();
        if (e.is("Left") || e.is("S-Tab")) {
            selected = (selected + count - 1) % count;
        } else if (e.is("Right") || e.is("Tab")) {
            selected = (selected + 1) % count;
        } else if (e.is("Enter") || e.is(" ")) {
            return selected;
        } else if (e.is("Esc")) {
            return -1;
        } else if (clicked(e) && e.mouse.y == y) {
            for (int i = 0; i < count; ++i) {
                const auto [from, to] = places[static_cast<std::size_t>(i)];
                if (from <= e.mouse.x && e.mouse.x < to) return i;
            }
        } else if (e.typed) {
            // The letter as it is, then the letter of the English button, then the same key in another layout.
            const std::string typed = lower_text(e.text);
            for (int i = 0; i < count; ++i) {
                if (typed == lower_text(labels[static_cast<std::size_t>(i)].letter())) return i;
            }
            for (int i = 0; i < count; ++i) {
                if (typed == lower_text(label_of(buttons[static_cast<std::size_t>(i)]).letter())) return i;
            }
            for (int i = 0; i < count; ++i) {
                if (hot_matches(e, labels[static_cast<std::size_t>(i)].letter())) return i;
            }
        }
    }
}

bool Ui::confirm(const std::string& title, const std::string& text, bool yes) {
    return ask(title, text, {to_translate("&Yes"), to_translate("&No")}, yes ? 0 : 1) == 0;
}

// ---------------------------------------------------------------- lists
std::optional<std::size_t> Ui::choose(const std::string& title, const std::vector<Item>& items, std::size_t selected,
                                      const std::string& hint, bool filter) {
    // There may be tens of thousands of lines: what can be counted once is counted here.
    std::vector<std::string> folded;
    int wide = std::max({24, text_width(title) + 4, text_width(hint) - 2});
    for (const Item& i : items) {
        wide = std::max(wide, text_width(i.text));
        if (filter) folded.push_back(fold(i.text));
    }
    std::vector<std::size_t> seen(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) seen[i] = i;
    std::string query;
    int at = static_cast<int>(std::min(selected, items.empty() ? 0 : items.size() - 1)), top = 0;
    const auto look = [&](const std::string& text) {
        const std::size_t now = seen.empty() ? 0 : seen[static_cast<std::size_t>(at)];
        query = text;
        const std::string word = fold(query);
        seen.clear();
        at = 0;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (folded[i].find(word) == std::string::npos) continue;
            if (i == now) at = static_cast<int>(seen.size());
            seen.push_back(i);
        }
    };
    while (true) {
        const int extra = filter || !hint.empty() ? 1 : 0, total = static_cast<int>(seen.size());
        draw_background();
        const Box b = centered(std::min(wide + 6, width() - 4), std::max(1, std::min(total, height() - 6 - extra)) + 2 + extra);
        frame(b, title);
        const int rows = std::max(1, b.h - 2 - extra);
        top = scrolled(top, at, rows, total);
        for (int i = 0; i < rows && top + i < total; ++i) {
            const Item& item = items[seen[static_cast<std::size_t>(top + i)]];
            const bool active = top + i == at;
            const Role role = item.special ? (active ? Role::folder_selected : Role::folder)
                                           : (active ? Role::list_selected : Role::dialog);
            fill(b.x + 1, b.y + 1 + i, b.w - 2, role);
            put(b.x + 2, b.y + 1 + i, item.text, role, b.w - 4);
        }
        scroll_bar(b.x + b.w - 1, b.y + 1, rows, top, total);
        if (extra) {
            const std::string line = !query.empty()                ? tr("Filter: ") + query
                                     : filter && hint.empty() ? tr("Start typing to filter")
                                                                   : hint;
            put(b.x + 2, b.y + b.h - 2, line, Role::dialog_hot, b.w - 4);
        }
        show();
        const Event e = read();
        const int last = total - 1;
        if (e.is("Esc")) {
            if (query.empty()) return std::nullopt;
            look("");
        } else if (e.is("Enter")) {
            if (seen.empty()) return std::nullopt;
            return seen[static_cast<std::size_t>(at)];
        } else if (filter && e.is("Backspace")) {
            if (!query.empty()) {
                drop_last(query);
                look(query);
            }
        } else if (filter && (e.typed || e.type == Event::Type::paste)) {
            look(query + e.text);
        } else if (last < 0) {
            continue;
        } else if (e.is("Up")) {
            at = at == 0 ? last : at - 1;
        } else if (e.is("Down")) {
            at = at == last ? 0 : at + 1;
        } else if (e.is("PgUp")) {
            at = std::max(0, at - rows);
        } else if (e.is("PgDn")) {
            at = std::min(last, at + rows);
        } else if (e.is("Home") || e.is("C-Home")) {
            at = 0;
        } else if (e.is("End") || e.is("C-End")) {
            at = last;
        } else if (const int n = wheel(e)) {
            at = std::clamp(at + n, 0, last);
        } else if (clicked(e) && e.mouse.y > b.y && e.mouse.y <= b.y + rows && e.mouse.x > b.x && e.mouse.x < b.x + b.w - 1) {
            const int i = top + e.mouse.y - b.y - 1;
            if (i > last) continue;
            at = i;
            if (is_double("list " + std::to_string(i))) return seen[static_cast<std::size_t>(at)];
        } else if (e.typed) {
            for (int step = 1; step <= total; ++step) {     // to the next line that begins with the letter
                const int i = (at + step) % total;
                const std::string& text = items[seen[static_cast<std::size_t>(i)]].text;
                const std::size_t from = text.find_first_not_of(' ');
                if (from != text.npos && hot_matches(e, text.substr(from, next_char(text, from) - from))) {
                    at = i;
                    break;
                }
            }
        }
    }
}

void Ui::check_list(const std::string& title, const std::function<std::vector<Mark>()>& rows,
                    const std::function<bool(std::size_t)>& toggle, const std::function<void(const std::string&)>& add,
                    const std::string& hint) {
    constexpr std::size_t fresh = std::string::npos;       // the line that adds what is typed
    std::string query;
    int at = 0, top = 0;
    while (true) {
        const std::vector<Mark> items = rows();
        std::vector<std::size_t> seen;
        const std::string word = to_utf8(join(split_words(from_utf8(query)), U" ")), folded = fold(word);
        bool exists = false;
        int wide = std::max(text_width(title), 44);
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (fold(items[i].text).find(folded) != std::string::npos) seen.push_back(i);
            exists = exists || lower_text(items[i].text) == lower_text(word);
            wide = std::max(wide, text_width(items[i].text));
        }
        if (add && !word.empty() && !exists) seen.push_back(fresh);
        const int total = static_cast<int>(seen.size());
        at = std::clamp(at, 0, std::max(0, total - 1));
        draw_background();
        const Box b = centered(std::min(wide + 10, width() - 4), std::max(5, std::min(std::max(total, 6), height() - 7) + 3));
        frame(b, title);
        const int n = std::max(1, b.h - 3);
        top = scrolled(top, at, n, total);
        for (int i = 0; i < n && top + i < total; ++i) {
            const std::size_t k = seen[static_cast<std::size_t>(top + i)];
            const Mark m = k == fresh ? Mark{"+", filled(tr("New: %s"), {word})} : items[k];
            const Role role = top + i == at ? Role::list_selected : Role::dialog;
            fill(b.x + 1, b.y + 1 + i, b.w - 2, role);
            put(b.x + 2, b.y + 1 + i, m.sign + "  " + m.text, role, b.w - 4);
        }
        scroll_bar(b.x + b.w - 1, b.y + 1, n, top, total);
        put(b.x + 2, b.y + b.h - 2, query.empty() ? hint : tr("Filter: ") + query, Role::dialog_hot, b.w - 4);
        show();
        const Event e = read();
        const auto act = [&] {              // returns true if it was the last thing to do
            if (total == 0) return false;
            const std::size_t k = seen[static_cast<std::size_t>(at)];
            if (k != fresh) return toggle(k);
            add(word);
            query.clear();
            return false;
        };
        if (e.is("Esc")) {
            if (query.empty()) return;
            query.clear();
        } else if (e.is("Enter")) {
            if (act()) return;
        } else if (e.is("Up") || e.is("Down")) {
            at += e.is("Down") ? 1 : -1;
        } else if (e.is("PgUp") || e.is("PgDn")) {
            at += e.is("PgDn") ? n : -n;
        } else if (e.is("Home") || e.is("End")) {
            at = e.is("Home") ? 0 : total - 1;
        } else if (e.is("Backspace")) {
            if (!query.empty()) drop_last(query);
        } else if (const int step = wheel(e)) {
            at += step;
        } else if (clicked(e) && e.mouse.y > b.y && e.mouse.y <= b.y + n && e.mouse.x > b.x && e.mouse.x < b.x + b.w - 1) {
            if (top + e.mouse.y - b.y - 1 < total) {
                at = top + e.mouse.y - b.y - 1;
                if (act()) return;
            }
        } else if (e.typed || e.type == Event::Type::paste) {
            query += e.text;
            at = 0;
        }
    }
}

// ---------------------------------------------------------------- fields
TextField Ui::field(TextField::Lines lines, const std::string& text) {
    TextField f(lines, text);
    f.clipboard = [this] { return desktop.paste().value_or(""); };
    return f;
}

std::optional<SavedDraft> Ui::offer_draft(const std::string& title, const Json& place, const std::string& now) {
    if (place.is_null()) return std::nullopt;
    std::vector<SavedDraft> all;
    try {
        all = saved_drafts(drafts_);
    } catch (const DiskError&) {                    // no reason not to let the user write: the window tells that no draft is kept
    }
    std::reverse(all.begin(), all.end());           // the last one first
    for (const SavedDraft& d : all) {
        if (d.place != place) continue;
        if (d.text.empty() || d.text == now) {      // nothing to save, or saved a moment before the end
            try {
                disk_.remove(d.file);
            } catch (const DiskError&) {
            }
            continue;
        }
        std::string beginning = clipped(d.text, 300);
        if (beginning.size() < d.text.size()) beginning += "...";
        const int what = ask(title, filled(tr("This text was typed on %s and not saved:\n\n%s"), {d.time.substr(0, 10), beginning}),
                             {to_translate("&Take it back"), to_translate("&Delete it"), to_translate("&Later")});
        if (what == 0) return d;
        if (what == 1) disk_.remove(d.file);
        if (what < 0 || what == 2) return std::nullopt;
    }
    return std::nullopt;
}

namespace {

// The draft that the program writes while it waits for keys.
class Watched {
public:
    Watched(Draft*& where, Draft& draft) : where_(where), draft_(draft) { where_ = &draft; }
    // Without discard() it is not finished: the window is being closed, or something went wrong.
    ~Watched() {
        where_ = nullptr;
        draft_.flush();
    }
    Watched(const Watched&) = delete;
    Watched& operator=(const Watched&) = delete;

private:
    Draft*& where_;
    Draft& draft_;
};

}  // namespace

std::optional<std::vector<std::string>> Ui::form(const std::string& title, const std::vector<Field>& fields, int wide,
                                                 const std::function<void(const std::vector<std::string>&)>& save,
                                                 const Json& place) {
    std::vector<TextField> edits;
    for (const Field& f : fields) {
        edits.push_back(field(TextField::Lines::one, f.value));
        edits.back().select_all();
    }
    // A draft is one text, so only the first field is kept.
    Draft draft(disk_, drafts_, place);
    if (const auto old = offer_draft(title, place, edits[0].text())) {
        edits[0].set(old->text);
        draft.adopt(*old);
    }
    std::string kept = edits[0].text();
    const Watched watched(draft_, draft);
    std::size_t focus = 0;
    while (true) {
        draw_background();
        const Box b = centered(wide, static_cast<int>(fields.size()) * 2 + 4);
        frame(b, title);
        // The active field is drawn last: the cursor is in it.
        for (std::size_t k = 1; k <= fields.size(); ++k) {
            const std::size_t i = (focus + k) % fields.size();
            const int y = b.y + 1 + static_cast<int>(i) * 2;
            put(b.x + 3, y, fields[i].label, Role::dialog, b.w - 6);
            edits[i].draw(screen, b.x + 3, y + 1, b.w - 6, 1, palette[i == focus ? Role::input_active : Role::input]);
        }
        put(b.x + 3, b.y + b.h - 2,
            fields.size() > 1 ? tr("Enter - OK   Esc - cancel   Tab - next field") : tr("Enter - OK   Esc - cancel"),
            Role::dialog_hot, b.w - 6);
        show();
        const Event e = read();
        if (e.is("Esc")) {
            draft.discard();
            return std::nullopt;
        }
        if (e.is("Enter") || e.is("F2") || e.is("C-s")) {
            std::vector<std::string> out;
            for (const TextField& f : edits) out.push_back(f.text());
            try {
                if (save) save(out);
            } catch (const std::exception& error) {     // the text stays in the window
                message(title, filled(tr("Not saved: %s"), {error.what()}), true);
                continue;
            }
            draft.discard();
            return out;
        }
        if (e.is("Tab") || e.is("Down")) {
            focus = (focus + 1) % fields.size();
        } else if (e.is("S-Tab") || e.is("Up")) {
            focus = (focus + fields.size() - 1) % fields.size();
        } else if (clicked(e)) {
            for (std::size_t i = 0; i < edits.size(); ++i) {
                if (edits[i].click(e.mouse.x, e.mouse.y)) focus = i;
            }
        } else {
            edits[focus].handle(e);
            if (!place.is_null() && edits[0].text() != kept) draft.change(kept = edits[0].text());
        }
    }
}

std::optional<std::string> Ui::prompt(const std::string& title, const std::string& label, const std::string& value, int wide) {
    auto out = form(title, {{label, value}}, wide);
    return out ? std::optional(std::move(out->front())) : std::nullopt;
}

void Ui::edit_text(const std::string& title, const std::string& text, const Json& place,
                   const std::function<void(const std::string&)>& save) {
    TextField box = field(TextField::Lines::many, text);
    Draft draft(disk_, drafts_, place);
    if (const auto old = offer_draft(title, place, box.text())) {
        box.set(old->text);
        draft.adopt(*old);
    }
    std::string kept = box.text();
    const Watched watched(draft_, draft);
    const auto store = [&] {
        try {
            save(box.text());
        } catch (const std::exception& error) {
            message(title, filled(tr("Not saved: %s"), {error.what()}), true);
            return false;
        }
        draft.discard();
        return true;
    };
    while (true) {
        draw_background();
        const Box b = centered(std::max(50, width() * 2 / 3), std::max(8, height() * 2 / 3));
        frame(b, title);
        box.draw(screen, b.x + 2, b.y + 1, b.w - 4, b.h - 3, palette[Role::input]);
        put(b.x + 2, b.y + b.h - 2,
            draft.problem().empty() ? tr("F2 - save   Esc - cancel   Ctrl+Z - undo") : filled(tr("No draft is kept: %s"), {draft.problem()}),
            Role::dialog_hot, b.w - 4);
        show();
        const Event e = read();
        if (e.is("F2") || e.is("C-s")) {
            if (store()) return;
        } else if (e.is("Esc")) {
            const int what = !box.changed() ? 1
                                            : ask(title, tr("The text has changed."),
                                                  {to_translate("&Save"), to_translate("&Throw away"), to_translate("&Back")});
            if (what == 0 && store()) return;
            if (what == 1) {
                draft.discard();
                return;
            }
        } else if (clicked(e)) {
            box.click(e.mouse.x, e.mouse.y);
        } else if (const int n = wheel(e)) {
            for (int i = 0; i < std::abs(n); ++i) box.handle(Event::key(n < 0 ? "Up" : "Down"));
        } else {
            box.handle(e);
            if (!place.is_null() && box.text() != kept) draft.change(kept = box.text());
        }
    }
}

// ---------------------------------------------------------------- texts
bool Ui::view_text(const std::string& title, const std::string& text, const std::string& hint, const std::string& go,
                   std::optional<int> beside) {
    std::vector<std::string> source, lines;
    for (std::size_t i = 0; i <= text.size();) {
        const std::size_t end = std::min(text.find('\n', i), text.size());
        source.push_back(text.substr(i, end - i));
        i = end + 1;
    }
    int top = 0, wide = -1;
    while (true) {
        const int room = std::max(4, std::min(std::max({widest(source), text_width(title) + 4, text_width(hint)}), std::min(width() - 8, 84)));
        if (room != wide) {
            lines.clear();
            for (const std::string& l : source) {
                if (text_width(l) <= room) {
                    lines.push_back(l);
                } else {                    // the rest of a line begins where the line does
                    std::size_t lead = std::min(l.find_first_not_of(' '), l.size());
                    if (lead > 8 || static_cast<int>(lead) > room / 2) lead = 0;
                    for (const std::string& part : wrapped(std::string_view(l).substr(lead), room - static_cast<int>(lead))) {
                        lines.push_back(std::string(lead, ' ') + part);
                    }
                }
            }
            wide = room;
        }
        const int total = static_cast<int>(lines.size());
        draw_background();
        const int extra = hint.empty() ? 0 : 1;
        Box b = centered(room + 4, total + 2 + extra);
        if (beside && height() >= 14) {
            const int above = *beside, below = height() - *beside - 2;      // the rows there, without the shadow
            b.h = std::min(b.h, std::max(5, std::max(above, below)));
            b.y = below >= above ? *beside + 1 : std::max(0, *beside - b.h);
        }
        frame(b, title);
        const int rows = std::max(1, b.h - 2 - extra);
        top = std::clamp(top, 0, std::max(0, total - rows));
        for (int i = 0; i < rows && top + i < total; ++i) {
            const std::string& l = lines[static_cast<std::size_t>(top + i)];
            const bool heading = l.starts_with("## ");
            put(b.x + 2, b.y + 1 + i, heading ? l.substr(3) : l, heading ? Role::dialog_title : Role::dialog, b.w - 4);
        }
        if (extra) put(b.x + 2, b.y + b.h - 2, hint, Role::dialog_hot, b.w - 4);
        scroll_bar(b.x + b.w - 1, b.y + 1, rows, top, total);
        show();
        const Event e = read();
        if (go == "Enter" && e.is("Enter")) return true;
        if (e.is("Esc") || e.is("Enter") || e.is("F1") || e.is("F10") || hot_matches(e, "q")) return false;
        if (!go.empty() && hot_matches(e, go)) return true;
        if (e.is("Up") || e.is("Down")) {
            top += e.is("Down") ? 1 : -1;
        } else if (e.is("PgUp")) {
            top -= rows - 1;
        } else if (e.is("PgDn") || e.is(" ")) {
            top += rows - 1;
        } else if (e.is("Home") || e.is("C-Home")) {
            top = 0;
        } else if (e.is("End") || e.is("C-End")) {
            top = total;
        } else {
            top += wheel(e);
        }
    }
}

bool Ui::wait(const std::string& title, const std::function<std::string()>& text, const std::function<bool()>& done) {
    while (!done()) {
        const auto lines = wrapped(text(), std::max(10, std::min(60, width() - 8)));
        draw_background();
        const Box b = centered(std::max({widest(lines), text_width(title) + 4, 40}) + 6, static_cast<int>(lines.size()) + 4);
        frame(b, title);
        for (int i = 0; i < std::min(static_cast<int>(lines.size()), b.h - 3); ++i) {
            put(b.x + 3, b.y + 1 + i, lines[static_cast<std::size_t>(i)], Role::dialog, b.w - 6);
        }
        put(b.x + 3, b.y + b.h - 2, tr("Esc - stop"), Role::dialog_hot, b.w - 6);
        show();
        const auto e = next(100);           // other keys pressed meanwhile are not for the next window
        if (e && e->is("Esc")) return false;
    }
    return true;
}

void Ui::progress(const std::string& title, const std::string& what, std::size_t done, std::size_t total) {
    draw_background();
    const Box b = centered(66, 7);
    frame(b, title);
    const int room = std::max(0, b.w - 6);
    const std::string count = total ? filled(tr("%d of %d"), {done, total}) : tr("Looking for files...");
    put(b.x + 3, b.y + 1, count, Role::dialog, room);
    put(b.x + 3, b.y + 2, clipped_left(what, room), Role::dialog, room);
    const int full = total ? static_cast<int>(static_cast<std::size_t>(room) * std::min(done, total) / total) : 0;
    put(b.x + 3, b.y + 3, repeated("█", full) + repeated("░", room - full), Role::dialog_border, room);
    put(b.x + 3, b.y + b.h - 2, tr("Esc - stop"), Role::dialog_hot, room);
    console_.write(screen.update());
}

}  // namespace dorli
