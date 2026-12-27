#include "app.h"

#include <algorithm>
#include <fstream>
#include <unordered_map>

#include "ai.h"
#include "backup.h"
#include "card_window.h"
#include "online.h"
#include "text.h"
#include "times.h"
#include "translate.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

// The widths of the window from which the panels are shown.
constexpr int browser_width = 100, details_width = 130;
constexpr std::chrono::milliseconds message_stays{300};

const std::vector<std::pair<std::string, std::string>> keys = {
    {"F1", "help"},     {"F2", "scan"},         {"F3", "add"},      {"F4", "card"},     {"F5", "sort"},    {"S-F5", "reverse"},
    {"F6", "status"},   {"F7", "rating"},       {"F8", "remove"},   {"F10", "menu"},    {"Enter", "read"}, {"M-x", "quit"},
    {"C-q", "quit"},    {"S-F10", "quit"},      {"C-a", "mark_all"}, {"C-t", "tags"},   {"C-l", "virtual"},
    {"F9", "recent"},   {"C-n", "notes"},      {"C-d", "online"}, {"C-p", "ask_ai"}, {"C-v", "ai_answer"},
    {"C-b", "browser"}, {"C-e", "details"}};

struct KeyHint {
    const char *key, *label, *command;
};
const std::vector<KeyHint> bottom = {
    {"1", to_translate("Help"), "help"},     {"2", to_translate("Scan"), "scan"},     {"3", to_translate("Add"), "add"},
    {"4", to_translate("Card"), "card"},     {"5", to_translate("Sort"), "sort"},     {"6", to_translate("Status"), "status"},
    {"7", to_translate("Rating"), "rating"}, {"8", to_translate("Remove"), "remove"}, {"9", to_translate("Recent"), "recent"}, {"10", to_translate("Menu"), "menu"}};

}  // namespace

const std::vector<App::Menu>& App::menus() {
    static const std::vector<Menu> all = {
        {to_translate("&Library"),
         {{to_translate("&Scan folders"), "scan"},
          {to_translate("&Folders..."), "folders"},
          {to_translate("&Add a book..."), "add"},
          {to_translate("B&ook folder..."), "book_folder"},
          {nullptr, nullptr},
          {to_translate("&Virtual libraries..."), "virtual"},
          {to_translate("&Tags of the library..."), "all_tags"},
          {to_translate("Sourc&es of facts..."), "sources"},
          {to_translate("&Dictionaries..."), "dictionaries"},
          {nullptr, nullptr},
          {to_translate("&Removed books..."), "removed"},
          {to_translate("&Unsaved texts..."), "drafts"},
          {nullptr, nullptr},
          {to_translate("&Back up the library..."), "backup"},
          {to_translate("Bring &cards in..."), "import"},
          {nullptr, nullptr},
          {to_translate("E&xit"), "quit"}}},
        {to_translate("&Book"),
         {{to_translate("&Read"), "read"},
          {to_translate("&Card..."), "card"},
          {to_translate("Show co&ver"), "cover"},
          {nullptr, nullptr},
          {to_translate("&Status..."), "status"},
          {to_translate("Ra&ting..."), "rating"},
          {to_translate("Ta&gs..."), "tags"},
          {nullptr, nullptr},
          {to_translate("&Notes and highlights..."), "notes"},
          {to_translate("Comment on the &book..."), "about_book"},
          {to_translate("E&xport the notes..."), "export"},
          {to_translate("&Pack with the notes (.dlbook)..."), "pack"},
          {nullptr, nullptr},
          {to_translate("Find facts &online..."), "online"},
          {to_translate("Facts &from the file again"), "reread"},
          {nullptr, nullptr},
          {to_translate("Ask an A&I: copy the request"), "ask_ai"},
          {to_translate("Take the &answer of the AI..."), "ai_answer"},
          {nullptr, nullptr},
          {to_translate("&Where is the file..."), "locate"},
          {to_translate("Re&move from the library"), "remove"},
          {to_translate("&Delete the file from the disk..."), "delete_file"}}},
        {to_translate("L&ist"),
         {{to_translate("&Continue reading..."), "recent"},
          {to_translate("&Notes of all the books..."), "all_notes"},
          {nullptr, nullptr},
          {to_translate("&Sort..."), "sort"},
          {to_translate("&Reverse the order"), "reverse"},
          {nullptr, nullptr},
          {to_translate("&Mark"), "mark"},
          {to_translate("Mark &all on the list"), "mark_all"},
          {to_translate("&Unmark all"), "unmark_all"}}},
        {to_translate("&View"),
         {{to_translate("&Color theme..."), "theme"},
          {to_translate("&Function key bar"), "key_bar"},
          {to_translate("&Mouse"), "mouse"},
          {nullptr, nullptr},
          {to_translate("&Tags panel"), "browser"},
          {to_translate("&Book panel"), "details"},
          {nullptr, nullptr},
          {to_translate("&Language..."), "language"}}},
        {to_translate("&Help"), {{to_translate("&Keys and commands"), "help"}, {to_translate("&About"), "about"}}}};
    return all;
}

App::App(Console& console, Desktop& desktop, Disk& disk, Library& books, Path settings_file, int colors)
    : ui(console, desktop, disk, books.cards().drafts_dir()),
      library(books),
      settings(Settings::load(settings_file)),
      disk_(disk),
      settings_file_(std::move(settings_file)),
      colors_(colors),
      browser_(*this),
      details_(*this) {
    set_language(settings.language);
    ui.palette.apply(settings.theme, settings.bold, colors_);
    ui.use_mouse(settings.mouse);
    has_dornix_ = dornix_library().has_value();
    for (const Path& cover : list_files(library.cards().root() / "covers")) {       // shown the last time
        std::error_code e;
        std::filesystem::remove(library.cards().root() / "covers" / cover, e);
    }
}

void App::run(const std::vector<std::string>& paths) {
    const Ui::Under under(ui, [this] { draw(); });
    try {
        guarded([&] { reload(); });
        if (!library.broken().empty()) {
            say(filled(tr("Cards that cannot be read: %d. Help, About lists them"), {library.broken().size()}), true);
        }
        guarded([&] { open_paths(paths); });
        const auto unsaved = saved_drafts(library.cards().drafts_dir());
        if (std::any_of(unsaved.begin(), unsaved.end(), [](const SavedDraft& d) { return d.place.contains("books") || d.place.contains("book"); })) {
            guarded([&] { cmd_drafts(); });
        }
        while (running_) {
            if (!ui.busy()) {
                ui.draw_background();
                ui.show();
            }
            const Event e = ui.read();
            if (!message_.empty() && std::chrono::steady_clock::now() - message_time_ > message_stays) message_.clear();
            guarded([&] { handle(e); });
        }
    } catch (const Closed&) {           // everything on the way here has saved what it held
    }
    library.commit();
}

void App::guarded(const std::function<void()>& action) {
    std::string text;
    try {
        action();
        return;
    } catch (const DiskError& e) {              // a full disk, a folder without write permission
        text = e.what();
    } catch (const LibraryError& e) {
        text = reason_text(e.what());
    } catch (const std::exception& e) {
        const Path log = library.cards().root() / "errors.log";
        std::ofstream(log, std::ios::app) << utc_now() << " " << DORLI_VERSION << " " << e.what() << "\n";
        text = filled(tr("Something went wrong in the program: %s\nYour data is safe. The details are in the file:\n%s"),
                      {e.what(), utf8_of(log)});
    }
    try {
        library.commit();                       // what was already done stays
        reload();
    } catch (const std::exception&) {           // the first error is the one to tell
    }
    ui.message(tr("Error"), text, true);
}

void App::open_paths(const std::vector<std::string>& paths) {
    std::vector<Path> files;
    bool folders = false;
    for (const std::string& p : paths) {
        const Path path = full_path(path_of(p));
        std::error_code e;
        if (std::filesystem::is_directory(path, e)) {
            const std::string name = utf8_of(path);
            const auto known = library.folders();
            if (std::none_of(known.begin(), known.end(), [&](const Folder& f) { return f.path == name; })) library.set_folder({name});
            folders = true;
        } else {
            files.push_back(path);
        }
    }
    if (folders) scan();
    std::vector<std::string> found;
    for (const Path& f : files) {
        for (std::string& id : add_file(f)) found.push_back(std::move(id));
    }
    keep_books(found);
}

// ---------------------------------------------------------------- the list
void App::reload(std::string select) {
    if (select.empty() && selected()) select = selected()->id;
    card_.reset();
    std::erase_if(marks_, [&](const std::string& id) { return !library.rows().contains(id); });
    std::string query;
    bool found = false;
    for (const auto& v : library.virtual_libraries()) {
        if (v.name != settings.virtual_library) continue;
        query = v.query;
        found = true;
    }
    if (!found) settings.virtual_library.clear();
    base_ = library.find(query, order_named(settings.sort).value_or(Order::author), settings.sort_reverse);
    browser_.load(base_);
    filter(select);
}

void App::filter(const std::string& select) {
    const RowTest test = compile_query(query_);
    view_.clear();
    for (const Row* r : base_) {                    // they are sorted already
        if (!test || test(*r)) view_.push_back(r);
    }
    const auto same = std::find_if(view_.begin(), view_.end(), [&](const Row* r) { return r->id == select; });
    if (same != view_.end()) at_ = static_cast<int>(same - view_.begin());
    at_ = std::clamp(at_, 0, std::max(0, static_cast<int>(view_.size()) - 1));
}

void App::set_query(const std::string& query) {
    const std::string now = selected() ? selected()->id : "";
    query_ = query;
    filter(now);
}

void App::apply_filter(const std::string& query, bool add) {
    std::string next = query;
    if (const std::size_t at = query_.find(query); add && at != query_.npos) {
        next = to_utf8(join(split_words(from_utf8(query_.substr(0, at) + " " + query_.substr(at + query.size()))), U" "));
    } else if (add) {
        next = query_ + (query_.empty() || query_.ends_with(' ') ? "" : " ") + query;
    } else if (query == query_) {
        next.clear();
    }
    set_query(next);
}

void App::open_virtual(const std::string& name) {
    settings.virtual_library = name;
    save_settings();
    query_.clear();
    marks_.clear();
    reload();
}

const Json* App::selected_card() {
    const Row* row = selected();
    if (!row) return nullptr;
    if (!card_ || card_->first != row->id) card_ = {row->id, library.get(row->id).value_or(Json())};
    return card_->second.is_null() ? nullptr : &card_->second;
}

std::vector<std::string> App::targets() const {
    if (!marks_.empty()) {              // in the order of the list, then the ones that are not on it now
        std::vector<std::string> out;
        for (const Row* r : base_) {
            if (marks_.contains(r->id)) out.push_back(r->id);
        }
        const std::set<std::string> listed(out.begin(), out.end());
        std::set_difference(marks_.begin(), marks_.end(), listed.begin(), listed.end(), std::back_inserter(out));
        return out;
    }
    return selected() ? std::vector{selected()->id} : std::vector<std::string>{};
}

void App::say(const std::string& text, bool error) {
    message_ = text;
    message_is_error_ = error;
    message_time_ = std::chrono::steady_clock::now();
}

void App::save_settings() {
    if (!settings.save(disk_, settings_file_)) say(tr("The settings cannot be saved"), true);
}

// ---------------------------------------------------------------- many books
bool App::for_each_book(const std::string& title, const std::vector<std::string>& ids,
                        const std::function<void(const std::string&)>& step) {
    const auto finish = [&] {
        library.commit();
        if (ids.size() > 1) disk_.flush();
        reload();
    };
    using Clock = std::chrono::steady_clock;
    Clock::time_point drawn{};
    bool whole = true;
    try {
        for (std::size_t n = 0; n < ids.size() && whole; ++n) {
            step(ids[n]);
            library.tick();
            if (ids.size() < 50 || Clock::now() - drawn < std::chrono::milliseconds(100)) continue;
            const auto row = library.rows().find(ids[n]);
            ui.progress(title, row == library.rows().end() ? "" : row->second.title, n + 1, ids.size());
            drawn = Clock::now();
            const auto e = ui.poll();
            if (e && e->is("Esc")) whole = !ui.confirm(title, tr("Stop? What is already changed stays changed."), false);
        }
    } catch (...) {
        try {
            finish();
        } catch (const std::exception&) {       // the first error is the one to tell
        }
        throw;
    }
    finish();
    return whole;
}

void App::change_cards(const std::vector<std::string>& ids, const std::function<bool(Json&)>& change) {
    for_each_book(tr("Changing the cards"), ids, [&](const std::string& id) {
        if (ids.size() == 1) {
            library.update(id, change);
        } else if (library.get(id)) {           // one card that cannot be read does not stop the others
            library.update(id, change, true);
        }
    });
}

// ---------------------------------------------------------------- drawing
std::pair<int, int> App::panels(int w) const {
    int left = 0, right = 0;
    if (focus_ == Focus::browser || (settings.browser && w >= browser_width)) left = std::min(std::clamp(w / 6, 26, 36), w - 8);
    if (settings.details && w >= details_width) right = std::min(60, w * 3 / 10);
    return {left, right};
}

void App::draw() {
    const int w = ui.width(), h = ui.height();
    ui.screen.clear(ui.palette[Role::text]);
    if (w < 20 || h < 5) {
        ui.put(0, 0, tr("Window too small"), Role::text);
        return;
    }
    draw_menu_bar(w);
    keys_y_ = settings.key_bar ? h - 1 : -1;
    status_y_ = settings.key_bar ? h - 2 : h - 1;
    if (focus_ == Focus::details && panels(w).second == 0) focus_ = Focus::list;
    const auto [left, right] = panels(w);
    left_ = left;
    right_ = w - right;
    draw_list(left, w - left - right);
    if (left > 0) browser_.draw(1, status_y_ - 1, left, focus_ == Focus::browser);
    if (right > 0) details_.draw(right_, 1, right, status_y_ - 1, focus_ == Focus::details);
    draw_status(w);
    if (keys_y_ >= 0) draw_keys(w);
}

void App::draw_menu_bar(int w) {
    ui.fill(0, 0, w, Role::menu);
    int total = 1;
    std::vector<Label> titles;
    for (const Menu& m : menus()) {
        titles.push_back(label_of(tr(m.title)));
        total += text_width(titles.back().text) + 2;
    }
    const int pad = total <= w ? 2 : 1;             // in a narrow window the titles stand closer
    int x = pad == 1 ? 0 : 1;
    menu_places_.clear();
    for (const Label& t : titles) {
        const int size = text_width(t.text) + pad;
        if (x + size > w) break;
        ui.put_label(x + 1, 0, t, ui.palette[Role::menu], ui.palette[Role::menu_hot]);
        menu_places_.emplace_back(x, x + size);
        x += size;
    }
    const std::string name = settings.virtual_library.empty() ? "dorli-cpp" : settings.virtual_library;
    if (x + text_width(name) + 3 <= w) ui.put(w - text_width(name) - 1, 0, name, Role::menu_name);
}

std::vector<App::Column> App::columns(int x0, int w) const {
    const auto wide = [](const std::string& title, int least) { return std::max(least, text_width(title)); };
    std::vector<Column> right;
    if (w >= 46) right.push_back({"format", tr("Format"), 0, wide(tr("Format"), 5)});
    right.push_back({"percent", tr("Read"), 0, wide(tr("Read"), 5)});
    if (w >= 64) {
        int size = 0;
        for (const char* s : {"new", "reading", "finished", "paused"}) size = std::max(size, text_width(status_name(s)));
        right.push_back({"status", tr("Status"), 0, size});
    }
    if (w >= 110) right.push_back({"rating", tr("Rating"), 0, wide(tr("Rating"), 5)});
    int rest = w - 3;
    for (const Column& c : right) rest -= c.w + 1;
    const int author = std::min(32, rest * 3 / 10), series = w >= 76 ? std::min(34, rest / 4) : 0;
    std::vector<Column> out = {{"author", tr("Author"), 0, author},
                               {"title", tr("Title"), 0, rest - author - 1 - (series > 0 ? series + 1 : 0)}};
    if (series > 0) out.push_back({"series", tr("Series"), 0, series});
    out.insert(out.end(), right.begin(), right.end());
    int x = x0 + 2;
    for (Column& c : out) {
        c.x = x;
        x += c.w + 1;
    }
    return out;
}

std::string App::cell(const Row& r, const std::string& key) const {
    if (key == "author") return r.sort;
    if (key == "title") return r.title;
    if (key == "series") return r.series.empty() || r.number.empty() ? r.series : r.series + " #" + r.number;
    if (key == "format") return to_utf8(upper(from_utf8(r.format))) + (r.drm ? "!" : "");
    if (key == "percent") {
        if (r.percent <= 0) return "";
        const std::string n = std::to_string(static_cast<int>(r.percent));
        return std::string(3 - std::min<std::size_t>(3, n.size()), ' ') + n + "%";
    }
    if (key == "status") return r.missing ? tr("Missing") : status_name(r.status);
    return stars(r.rating);
}

void App::draw_list(int x0, int w) {
    columns_ = columns(x0, w);
    ui.fill(x0, 1, w, Role::columns);
    for (const Column& c : columns_) {
        const bool active = c.key == settings.sort;
        const bool arrow = active && text_width(c.title) + 2 <= c.w;
        ui.put(c.x, 1, c.title + (!arrow ? "" : settings.sort_reverse ? " ^" : " v"), active ? Role::sorted : Role::columns, c.w);
    }
    page_ = std::max(1, status_y_ - 2);
    const int total = static_cast<int>(view_.size());
    top_ = std::max({at_ - page_ + 1, std::min({top_, at_, std::max(0, total - page_)}), 0});
    for (int i = 0; i < page_ && top_ + i < total; ++i) {
        const Row& r = *view_[static_cast<std::size_t>(top_ + i)];
        const bool active = top_ + i == at_;
        const int y = 2 + i;
        if (active) ui.fill(x0, y, w, Role::selected);
        if (marks_.contains(r.id)) ui.put(x0, y, "*", active ? Role::selected : Role::mark);
        for (const Column& c : columns_) {
            const bool bright = (c.key == "author" || c.key == "title") && !r.missing;
            ui.put(c.x, y, shortened(cell(r, c.key), c.w), active ? Role::selected : bright ? Role::text : Role::dim, c.w);
        }
    }
    ui.scroll_bar(x0 + w - 1, 2, page_, top_, total);
    if (total > 0) return;
    std::vector<std::string> lines;
    if (library.rows().empty()) {
        lines = {tr("The library is empty."), "", tr("F2 - choose a folder with books and scan it"), tr("F3 - add one book"),
                 tr("F10 - menu, F1 - help")};
        if (has_dornix_) lines.insert(lines.end() - 1, tr("Library, Bring cards in - take the cards of Dornix Library"));
    } else {
        lines = {base_.empty() ? tr("This virtual library is empty.") : tr("Nothing matches the filter. Esc clears it.")};
    }
    int size = 0;
    for (const std::string& l : lines) size = std::max(size, text_width(l));
    int y = 2 + std::max(0, (page_ - static_cast<int>(lines.size())) / 3);
    for (const std::string& l : lines) {
        if (y < status_y_) ui.put(x0 + std::max(1, (w - size) / 2), y++, l, Role::text, w - 1);
    }
}

void App::draw_status(int w) {
    const int y = status_y_, total = static_cast<int>(view_.size());
    ui.fill(0, y, w, Role::status);
    std::string right = filled(tr(" %d of %d "), {total ? at_ + 1 : 0, total});
    if (!query_.empty() && view_.size() != base_.size()) right += filled(tr("(all: %d) "), {base_.size()});
    if (!marks_.empty()) right = filled(tr(" Marked: %d "), {marks_.size()}) + right;
    const int size = text_width(right), room = w - size - 2;
    ui.put(w - size, y, right, Role::status_strong);
    if (!message_.empty()) {
        ui.put(1, y, message_, message_is_error_ ? Role::status_error : Role::status_strong, room);
    } else if (!query_.empty()) {
        ui.put(1, y, tr("Filter: ") + query_ + "_", Role::status_filter, room);
    } else if (const Row* r = selected()) {
        ui.put(1, y, (r->authors.empty() ? "" : r->authors + " - ") + r->title, Role::status, room);
    }
}

void App::draw_keys(int w) {
    const int count = static_cast<int>(bottom.size()), slot = w / count;
    ui.fill(0, keys_y_, w, Role::key_number);
    for (int i = 0; i < count; ++i) {
        const KeyHint& k = bottom[static_cast<std::size_t>(i)];
        const int x = i * slot, size = i + 1 < count ? slot : w - x, number = text_width(k.key);
        ui.put(x, keys_y_, k.key, Role::key_number);
        ui.fill(x + number, keys_y_, size - number - (i + 1 < count ? 1 : 0), Role::key_label);
        ui.put(x + number, keys_y_, tr(k.label), Role::key_label, size - number - 1);
    }
}

// ---------------------------------------------------------------- keys and the mouse
std::string App::key_of(const std::string& command) {
    for (const auto& [key, name] : keys) {
        if (name == command) return key;
    }
    return "";
}

void App::handle(const Event& e) {
    if (e.type == Event::Type::paste) {
        if (looks_like_answer(e.text)) {
            take_ai_answer(targets(), e.text);
            return;
        }
        set_query(query_ + to_utf8(join(split_words(from_utf8(e.text)), U" ")));
        return;
    }
    if (e.type == Event::Type::mouse) {
        on_mouse(e);
        return;
    }
    if (e.type != Event::Type::key) return;
    if (e.is("Tab") || e.is("S-Tab")) {
        std::vector<Focus> order = {Focus::list, Focus::browser};
        if (panels(ui.width()).second > 0) order.push_back(Focus::details);
        const auto now = static_cast<std::size_t>(std::find(order.begin(), order.end(), focus_) - order.begin()) % order.size();
        focus_ = order[(now + (e.is("Tab") ? 1 : order.size() - 1)) % order.size()];
        return;
    }
    if (focus_ != Focus::list) {
        if (focus_ == Focus::browser ? browser_.handle(e) : details_.handle(e)) return;
        if (e.is("Esc") || e.typed) focus_ = Focus::list;       // typing belongs to the list
        if (e.is("Esc")) return;
    }
    const int last = std::max(0, static_cast<int>(view_.size()) - 1);
    const std::unordered_map<std::string, int> moves = {{"Up", at_ - 1},       {"Down", at_ + 1}, {"PgUp", at_ - page_},
                                                        {"PgDn", at_ + page_}, {"Home", 0},       {"End", last},
                                                        {"C-Home", 0},         {"C-End", last}};
    if (const auto m = moves.find(e.text); m != moves.end() && !e.typed) {
        at_ = std::clamp(m->second, 0, last);
    } else if (e.is("Ins") || e.is("S-Down") || (e.is(" ") && query_.empty())) {
        cmd_mark();
    } else if (e.typed) {
        set_query(query_ + e.text);
    } else if (e.is("Backspace")) {
        set_query(query_.substr(0, prev_char(query_, query_.size())));
    } else if (e.is("Esc")) {
        if (query_.empty()) {
            marks_.clear();
        } else {
            set_query("");
        }
    } else {
        for (const auto& [key, command] : keys) {
            if (e.is(key)) return execute(command);
        }
        if (const auto menu = menu_for(e.text)) return run_menu(*menu);
        say(filled(tr("Key %s is not assigned"), {key_name(e.text)}));
    }
}

void App::on_mouse(const Event& e) {
    const int x = e.mouse.x, y = e.mouse.y, wheel = Ui::wheel(e);
    if (wheel == 0 && !Ui::clicked(e)) return;
    const bool between = y > 0 && y < status_y_;
    if (between && x < left_) {
        if (wheel) {
            browser_.handle(Event::key(wheel < 0 ? "Up" : "Down"));
        } else {
            browser_.click(y);
        }
    } else if (between && x >= right_) {
        if (wheel) {
            details_.scroll(wheel);
        } else {
            details_.click(x, y);
        }
    } else if (wheel) {
        at_ = std::clamp(at_ + wheel, 0, std::max(0, static_cast<int>(view_.size()) - 1));
    } else if (y == 0) {
        for (std::size_t i = 0; i < menu_places_.size(); ++i) {
            if (menu_places_[i].first <= x && x < menu_places_[i].second) return run_menu(i);
        }
    } else if (y == 1) {
        for (const Column& c : columns_) {
            if (c.x <= x && x <= c.x + c.w) return set_sort(c.key, c.key == settings.sort && !settings.sort_reverse);
        }
    } else if (y == keys_y_) {
        const int count = static_cast<int>(bottom.size()), slot = std::max(1, ui.width() / count);
        execute(bottom[static_cast<std::size_t>(std::min(x / slot, count - 1))].command);
    } else if (between && y < 2 + page_ && top_ + y - 2 < static_cast<int>(view_.size())) {
        at_ = top_ + y - 2;
        focus_ = Focus::list;
        if (ui.is_double("book " + selected()->id)) open_card();
    }
}

// ---------------------------------------------------------------- menus
// "M-x" -> the menu with this letter, in the language of the interface or in English.
std::optional<std::size_t> App::menu_for(const std::string& key) const {
    if (!key.starts_with("M-") || key.size() < 3 || next_char(key, 2) != key.size()) return std::nullopt;
    const Event letter = Event::character(key.substr(2));
    for (const bool translated : {true, false}) {
        for (std::size_t i = 0; i < menus().size(); ++i) {
            const char* title = menus()[i].title;
            if (hot_matches(letter, label_of(translated ? tr(title) : title).letter())) return i;
        }
    }
    return std::nullopt;
}

bool App::is_on(const std::string& command) const {
    return (command == "key_bar" && settings.key_bar) || (command == "mouse" && settings.mouse) ||
           (command == "reverse" && settings.sort_reverse) || (command == "browser" && settings.browser) ||
           (command == "details" && settings.details);
}

void App::run_menu(std::size_t menu) {
    int at = 0, top = 0;
    while (true) {
        std::vector<MenuItem> items = menus()[menu].items;
        // In a low window there are no lines between the parts.
        if (static_cast<int>(items.size()) + 3 > ui.height()) std::erase_if(items, [](const MenuItem& i) { return !i.label; });
        const int count = static_cast<int>(items.size());
        const auto item = [&](int i) -> const MenuItem& { return items[static_cast<std::size_t>(i)]; };
        at = std::min(at, count - 1);
        while (!item(at).label) ++at;
        ui.draw_background();
        const int w = ui.width();
        const auto place = menu < menu_places_.size() ? menu_places_[menu] : std::pair(std::max(0, w - 12), w);
        ui.fill(place.first, 0, place.second - place.first, Role::menu_selected);
        ui.put_label(place.first + 1, 0, label_of(tr(menus()[menu].title)), ui.palette[Role::menu_selected],
                     ui.palette[Role::menu_selected_hot]);
        int wide = 0, keys_wide = 0;
        for (const MenuItem& i : items) {
            if (!i.label) continue;
            wide = std::max(wide, text_width(label_of(tr(i.label)).text));
            keys_wide = std::max(keys_wide, text_width(key_name(key_of(i.command))));
        }
        const int rows = std::clamp(ui.height() - 3, 1, count);
        top = std::max(at - rows + 1, std::min({top, at, count - rows}));
        const int size = std::min(wide + keys_wide + 8, w);
        const Ui::Box b{std::min(place.first, std::max(0, w - size - 2)), 1, size, rows + 2};
        ui.frame(b, "", Role::menu, Role::menu, Role::menu);
        if (top > 0) ui.put(b.x + b.w - 3, b.y, "↑", Role::menu_hot);
        if (top + rows < count) ui.put(b.x + b.w - 3, b.y + b.h - 1, "↓", Role::menu_hot);
        for (int i = 0; i < rows; ++i) {
            const MenuItem& m = item(top + i);
            const int y = b.y + 1 + i;
            const Border& line = ui.palette.border;
            if (!m.label) {
                ui.put(b.x, y, std::string(line.left_tee) + repeated("─", b.w - 2) + std::string(line.right_tee), Role::menu);
                continue;
            }
            const bool active = top + i == at;
            const Role role = active ? Role::menu_selected : Role::menu, hot = active ? Role::menu_selected_hot : Role::menu_hot;
            ui.fill(b.x + 1, y, b.w - 2, role);
            if (is_on(m.command)) ui.put(b.x + 1, y, "√", hot);
            const std::string key = key_name(key_of(m.command));
            ui.put_label(b.x + 3, y, label_of(tr(m.label)), ui.palette[role], ui.palette[hot], b.w - 4);
            ui.put(b.x + b.w - 2 - text_width(key), y, key, role);
        }
        ui.show();
        const Event e = ui.read();
        const auto go = [&](std::size_t to) {
            menu = to;
            at = top = 0;
        };
        const std::size_t all = menus().size();
        if (e.is("Esc") || e.is("F10")) return;
        if (e.is("Left") || e.is("Right")) {
            go((menu + (e.is("Right") ? 1 : all - 1)) % all);
        } else if (e.is("Up") || e.is("Down")) {
            do {
                at = (at + (e.is("Down") ? 1 : count - 1)) % count;
            } while (!item(at).label);
        } else if (e.is("Home") || e.is("PgUp")) {
            at = 0;
        } else if (e.is("End") || e.is("PgDn")) {
            at = count - 1;
        } else if (e.is("Enter")) {
            return execute(item(at).command);
        } else if (e.type == Event::Type::mouse && e.mouse.button == 0) {
            const int x = e.mouse.x, y = e.mouse.y, i = top + y - b.y - 1;
            const bool inside = y > b.y && y <= b.y + rows && x >= b.x && x < b.x + b.w;
            if (Ui::clicked(e) && y == 0) {
                std::size_t hit = menu;
                for (std::size_t k = 0; k < menu_places_.size(); ++k) {
                    if (menu_places_[k].first <= x && x < menu_places_[k].second) hit = k;
                }
                if (hit == menu) return;
                go(hit);
            } else if (inside && item(i).label) {
                at = i;
                if (!e.mouse.pressed) return execute(item(i).command);      // the button is let go
            } else if (!inside && Ui::clicked(e)) {
                return;
            }
        } else if (const auto other = menu_for(e.text); other && !e.typed) {
            go(*other);
        } else if (e.typed) {
            for (const MenuItem& i : items) {
                if (i.label && hot_matches(e, label_of(tr(i.label)).letter())) return execute(i.command);
            }
        }
    }
}

void App::execute(const std::string& command) {
    static const std::unordered_map<std::string, std::function<void(App&)>> commands = {
        {"scan", &App::cmd_scan},
        {"folders", &App::cmd_folders},
        {"add", &App::cmd_add},
        {"book_folder", &App::cmd_book_folder},
        {"delete_file", &App::cmd_delete_file},
        {"virtual", &App::cmd_virtual},
        {"all_tags", &App::cmd_all_tags},
        {"removed", &App::cmd_removed},
        {"drafts", &App::cmd_drafts},
        {"backup", &App::cmd_backup},
        {"import", &App::cmd_import},
        {"quit", [](App& a) { a.running_ = false; }},
        {"card", &App::open_card},
        {"read", &App::cmd_read},
        {"recent", &App::cmd_recent},
        {"notes", &App::cmd_notes},
        {"all_notes", &App::cmd_all_notes},
        {"export", &App::cmd_export},
        {"pack", &App::cmd_pack},
        {"cover", [](App& a) { if (a.selected()) a.show_cover(std::string(a.selected()->id)); }},
        {"status", &App::cmd_status},
        {"rating", &App::cmd_rating},
        {"tags", &App::cmd_tags},
        {"about_book", &App::cmd_about_book},
        {"reread", &App::cmd_reread},
        {"online", [](App& a) { a.find_online(a.targets()); }},
        {"ask_ai", [](App& a) { a.ask_ai(a.targets()); }},
        {"ai_answer", [](App& a) { a.take_ai_answer(a.targets()); }},
        {"dictionaries", [](App& a) { show_dictionaries(a); }},
        {"sources", [](App& a) { choose_sources(a); }},
        {"locate", &App::cmd_locate},
        {"remove", &App::cmd_remove},
        {"sort", &App::cmd_sort},
        {"reverse", [](App& a) { a.set_sort(a.settings.sort, !a.settings.sort_reverse); }},
        {"mark", &App::cmd_mark},
        {"mark_all", &App::cmd_mark_all},
        {"unmark_all", [](App& a) { a.marks_.clear(); }},
        {"theme", &App::cmd_theme},
        {"key_bar", [](App& a) { a.toggle_panel(&Settings::key_bar, 0); }},
        {"mouse", &App::cmd_mouse},
        {"browser", [](App& a) { a.toggle_panel(&Settings::browser, browser_width); }},
        {"details", [](App& a) { a.toggle_panel(&Settings::details, details_width); }},
        {"language", &App::cmd_language},
        {"help", &App::show_help},
        {"about", &App::cmd_about},
        {"menu", [](App& a) { a.run_menu(0); }}};
    commands.at(command)(*this);
}

}  // namespace dorli
