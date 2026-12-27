#include "card_window.h"

#include <algorithm>

#include "ai.h"
#include "app.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

const std::vector<std::pair<std::string, const char*>> titles_of_fields = {
    {"title", to_translate("Title")},         {"authors", to_translate("Authors")},
    {"series", to_translate("Series")},       {"number", to_translate("No. in series")},
    {"year", to_translate("Year")},           {"lang", to_translate("Language")},
    {"publisher", to_translate("Publisher")}, {"isbn", to_translate("ISBN")},
    {"genres", to_translate("Genres")},       {"status", to_translate("Status")},
    {"rating", to_translate("Rating")},       {"tags", to_translate("Tags")},
    {"note", to_translate("Comment on the book")}, {"annotation", to_translate("Annotation")},
    {"ai", to_translate("AI opinion")}};
const std::vector<std::string> facts = {"title", "authors", "series", "number", "year", "lang", "publisher", "isbn", "genres"};
const std::vector<std::string> own = {"status", "rating", "tags", "note"};
constexpr std::size_t shown_titles = 100;
constexpr int two_columns = 90;             // the width of the window from which there are two

std::string one_line(std::string_view text) { return to_utf8(join(split_words(from_utf8(text)), U" ")); }

std::vector<std::string> split_list(std::string_view text) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i <= text.size();) {
        const std::size_t end = std::min(text.find(';', i), text.size());
        std::string part = one_line(text.substr(i, end - i));
        if (!part.empty() && std::find(out.begin(), out.end(), part) == out.end()) out.push_back(std::move(part));
        i = end + 1;
    }
    return out;
}

std::string short_size(std::int64_t bytes) {
    return bytes < 10240 ? std::to_string(bytes) + " B" : bytes < 10485760 ? std::to_string(bytes / 1024) + " K"
                                                                            : std::to_string(bytes / 1048576) + " M";
}

}  // namespace

bool is_list_field(const std::string& field) { return field == "authors" || field == "genres" || field == "tags"; }

std::string field_text(const Json& card, const std::string& field) {
    if (is_list_field(field)) {
        std::string out;
        for (const std::string& v : card_list(card, field)) out += (out.empty() ? "" : "; ") + v;
        return out;
    }
    if (field == "rating") return stars(card["rating"].get<int>());
    if (field == "ai") return short_opinion(assessment_of(card));
    const std::string text = card_text(card, field);
    return field == "status" ? status_name(text) : text;
}

std::string field_title(const std::string& field) {
    for (const auto& [name, title] : titles_of_fields) {
        if (name == field) return tr(title);
    }
    return field;
}

CardWindow::CardWindow(App& app, std::vector<std::string> ids) : app_(app), ids_(std::move(ids)) {}

bool CardWindow::load() {
    Shown fresh;
    for (std::size_t n = 0; n < ids_.size(); ++n) {
        if (n > 0 && n % 1000 == 0) app_.ui.progress(tr("Reading the cards"), "", n, ids_.size());
        auto card = app_.library.get(ids_[n]);
        if (!card) continue;
        for (const auto& item : (*card)["edits"].items()) fresh.edited.insert(item.key());
        if (fresh.titles.size() < shown_titles) fresh.titles.push_back(printable(card_text(*card, "title")));
        for (const auto& item : titles_of_fields) {
            const std::string& field = item.first;
            const std::string text = field_text(*card, field);
            const auto [at, first] = fresh.values.try_emplace(field, text);
            if (!first && at->second && *at->second != text) at->second.reset();
        }
        if (fresh.count++ == 0) fresh.card = std::move(*card);
    }
    if (fresh.count == 0) return false;
    shown_ = std::move(fresh);
    return true;
}

std::string CardWindow::run() {
    Ui& ui = app_.ui;
    if (!load()) {
        ui.message(tr("Book card"), tr("The card cannot be read."), true);
        return "";
    }
    const Ui::Under under(ui, [this] { draw(); });
    while (true) {
        ui.draw_background();
        ui.show();
        const Event e = ui.read();
        if (e.is("Esc") || e.is("F4") || e.is("F10") || hot_matches(e, "q")) return "";
        if (move(e)) continue;
        std::string query;
        if (e.is("C-p") || e.is("C-v") || (e.type == Event::Type::paste && looks_like_answer(e.text))) {
            ask_ai(e);
        } else if (e.is("Enter")) {
            edit(field_);
        } else if (e.is("Del")) {
            revert();
        } else if (e.is("F1")) {
            app_.show_help();
        } else if ((e.is("F5") || hot_matches(e, "c")) && shown_.count == 1) {
            app_.show_cover(ids_.front());
        } else if (e.is("C-d")) {
            app_.find_online(ids_);
            load();
        } else if (e.is("F6") || e.is("F7")) {
            edit(e.is("F6") ? "status" : "rating");
        } else if (hot_matches(e, "f")) {
            query = ask_filter();
        } else if (e.type == Event::Type::mouse) {
            query = on_mouse(e);
        }
        if (!query.empty()) return query;
    }
}

// ---------------------------------------------------------------- moving
std::map<std::string, CardWindow::Span> CardWindow::spans(std::vector<std::string>* order) const {
    std::map<std::string, Span> out;
    for (std::size_t c = 0; c < columns_.size(); ++c) {
        for (std::size_t i = 0; i < columns_[c].rows.size(); ++i) {
            const std::string& field = columns_[c].rows[i].field;
            if (field.empty()) continue;
            const int y = static_cast<int>(i);
            const auto [at, fresh] = out.try_emplace(field, Span{c, y, y});
            at->second.last = y;
            if (fresh && order) order->push_back(field);
        }
    }
    return out;
}

bool CardWindow::move(const Event& e) {
    if (e.type != Event::Type::key) return false;
    std::vector<std::string> order;
    const auto all = spans(&order);
    if (order.empty()) return false;
    const auto now = std::max<std::ptrdiff_t>(0, std::find(order.begin(), order.end(), field_) - order.begin());
    const Span here = all.at(field_);
    const auto last = static_cast<std::ptrdiff_t>(order.size()) - 1;
    std::ptrdiff_t next = now;
    if (e.is("Down") && here.first < top_ + rows_ && top_ + rows_ <= here.last) {
        top_ += 3;                      // a long text: its end first
        return true;
    }
    if (e.is("Up") && here.first < top_ && top_ <= here.last) {
        top_ -= 3;
        return true;
    }
    if (e.is("Up") || e.is("S-Tab")) {
        next = std::max<std::ptrdiff_t>(0, now - 1);
    } else if (e.is("Down") || e.is("Tab")) {
        next = std::min(last, now + 1);
    } else if (e.is("Home") || e.is("End")) {
        next = e.is("Home") ? 0 : last;
    } else if (e.is("PgUp") || e.is("PgDn") || e.is(" ")) {
        top_ += (rows_ - 1) * (e.is("PgUp") ? -1 : 1);
        return true;
    } else if (e.is("Left") || e.is("Right")) {
        int best = 1 << 30;
        for (std::size_t i = 0; i < order.size(); ++i) {        // the nearest field of the next column
            const Span& s = all.at(order[i]);
            const bool beside = e.is("Right") ? s.column == here.column + 1 : s.column + 1 == here.column;
            const int far = std::abs(s.first - here.first);
            if (beside && far < best) {
                best = far;
                next = static_cast<std::ptrdiff_t>(i);
            }
        }
    } else {
        return false;
    }
    field_ = order[static_cast<std::size_t>(next)];
    follow_ = true;
    return true;
}

// If the field has several values, the user chooses one.
std::string CardWindow::ask_filter() {
    if (!shown_.values[field_]) return "";
    std::vector<Value> found;
    for (Value& v : links(shown_.card, field_)) {
        if (!v.query.empty()) found.push_back(std::move(v));
    }
    if (found.size() < 2) return found.empty() ? "" : found.front().query;
    std::vector<Ui::Item> items;
    for (const Value& v : found) items.push_back({v.text});
    const auto i = app_.ui.choose(tr("Show the books with"), items);
    return i ? found[*i].query : "";
}

std::string CardWindow::on_mouse(const Event& e) {
    if (const int n = Ui::wheel(e)) {
        top_ += n;
        return "";
    }
    if (!Ui::clicked(e)) return "";
    const int x = e.mouse.x, y = e.mouse.y;
    if (y == app_.ui.height() - 1) {
        for (const Key& k : keys_) {
            if (k.from <= x && x < k.to) {
                app_.ui.push(k.name.size() == 1 ? Event::character(k.name) : Event::key(k.name));
            }
        }
        return "";
    }
    if (y < 1 || y > rows_) return "";
    for (const Column& c : columns_) {
        const auto i = static_cast<std::size_t>(top_ + y - 1);
        if (x < c.x || x >= c.x + c.w || i >= c.rows.size()) continue;
        const BoxRow& row = c.rows[i];
        if (std::string query = link_at(row.line, x - c.x); !query.empty()) return query;
        if (row.field.empty()) continue;
        if (row.field == field_) {
            app_.ui.push(Event::key("Enter"));      // the second click edits it
        } else {
            field_ = row.field;
        }
        return "";
    }
    return "";
}

// ---------------------------------------------------------------- editing
Json CardWindow::place(const std::string& field) const {
    std::vector<std::string> ids = ids_;
    std::sort(ids.begin(), ids.end());
    return {{"books", ids}, {"field", field}};
}

void CardWindow::save(const std::string& field, const Json& value) {
    Ui& ui = app_.ui;
    if (shown_.count > 1 && value.empty() && !ui.confirm(field_title(field), filled(tr("Clear this field in %d books?"), {shown_.count}))) return;
    app_.change_cards(ids_, [&](Json& card) {
        // A book is never left without a title: it goes back to that of the file.
        if (field == "title" && value.empty()) return card["edits"].erase("title") > 0;
        if (card_value(card, field) == value) return false;
        set_card_value(card, field, value);
        return true;
    });
    load();
}

void CardWindow::ask_ai(const Event& e) {
    const auto changed = e.type == Event::Type::paste ? app_.take_ai_answer(ids_, e.text) : e.is("C-v") ? app_.take_ai_answer(ids_) : app_.ask_ai(ids_);
    load();
    if (std::any_of(changed.begin(), changed.end(), [&](const std::string& id) { return std::find(ids_.begin(), ids_.end(), id) == ids_.end(); })) {
        app_.ui.message(field_title("ai"), tr("The answer was about another book. It is saved in its card."));
    }
}

void CardWindow::edit(const std::string& field) {
    if (shown_.count == 0 && !load()) {
        app_.ui.message(tr("Book card"), tr("The card cannot be read."), true);
        return;
    }
    const std::string label = field_title(field);
    if (field == "ai") {
        const Json opinion = shown_.count == 1 ? assessment_of(shown_.card) : Json::object();
        if (opinion.empty()) return ask_ai(Event::key("C-p"));
        app_.ui.view_text(shortened(printable(card_text(shown_.card, "title")), 50), opinion_text(opinion), tr("Esc - back"));
    } else if (field == "status") {
        if (const auto status = app_.ask_status(card_text(shown_.card, "status"))) save(field, *status);
    } else if (field == "rating") {
        if (const auto rating = app_.ask_rating(shown_.card["rating"])) save(field, *rating);
    } else if (field == "note" || field == "annotation") {
        app_.ui.edit_text(label, shown_.values[field].value_or(""), place(field), [&](const std::string& text) {
            save(field, to_utf8(strip(from_utf8(text))));
        });
    } else {
        const bool list = is_list_field(field);
        app_.ui.form(
            label, {{list ? filled(tr("%s (separate with a semicolon):"), {label}) : label + ":", shown_.values[field].value_or("")}}, 66,
            [&](const std::vector<std::string>& text) {
                save(field, list ? Json(split_list(text.front())) : Json(one_line(text.front())));
            },
            place(field));
    }
}

// Back to what the file of the book says.
void CardWindow::revert() {
    if (field_ == "ai") {
        if (shown_.values["ai"] == "" || !app_.ui.confirm(field_title("ai"), tr("Remove the opinion of the AI from the card?"), false)) return;
        app_.change_cards(ids_, [](Json& card) { return card.erase("assessment") > 0; });
        load();
        return;
    }
    if (!shown_.edited.contains(field_)) return;
    app_.change_cards(ids_, [&](Json& card) { return card["edits"].erase(field_) > 0; });
    load();
}

// ---------------------------------------------------------------- the boxes
CardWindow::Rows CardWindow::box(const std::string& title, const Lines& lines, int w, const std::vector<std::string>& fields,
                                 bool is_long) const {
    const Border& b = app_.ui.palette.border;
    const std::string name = clipped(" " + title + " ", w - 4), whole = is_long ? fields.front() : "";
    const int used = text_width(name);
    const std::string left(b.down), across(b.across);
    Rows out;
    out.push_back({{{0, std::string(b.top_left) + across, Role::box, ""},
                    {2, name, Role::head, ""},
                    {2 + used, repeated(across, w - 3 - used) + std::string(b.top_right), Role::box, ""}},
                   whole, is_long, true});
    for (std::size_t i = 0; i < lines.size(); ++i) {
        Line line = {{0, left, Role::box, ""}, {w - 1, left, Role::box, ""}};
        for (Run r : lines[i]) {
            r.x += 2;
            line.push_back(std::move(r));
        }
        out.push_back({std::move(line), is_long ? whole : i < fields.size() ? fields[i] : "", is_long, false});
    }
    out.push_back({{{0, std::string(b.bottom_left) + repeated(across, w - 2) + std::string(b.bottom_right), Role::box, ""}},
                   whole, is_long, true});
    return out;
}

Lines CardWindow::value_lines(const std::string& field, int w) const {
    const auto& text = shown_.values.at(field);
    if (!text) return paragraphs(tr("<different>"), w, Role::dim);
    if (text->empty()) return {{{0, "-", Role::dim, ""}}};
    if (field == "title") return paragraphs(printable(*text), w, Role::head);
    if (field == "note" || field == "annotation") return paragraphs(printable(*text), w);
    return flow(links(shown_.card, field), w);
}

CardWindow::Rows CardWindow::fields_box(const std::string& title, const std::vector<std::string>& fields, int w) const {
    const int inner = w - 4;
    int room = 0;
    const auto name_of = [](const std::string& f) { return f == "note" ? tr("Comment") : field_title(f); };
    for (const std::string& f : fields) room = std::max(room, text_width(name_of(f)));
    room = std::min(room + 2, std::max(4, inner / 2));
    Lines lines;
    std::vector<std::string> owners;
    const auto add = [&](const std::string& field, const std::string& label, Lines values, bool edited) {
        Lines more = shifted(labelled(clipped(label, room - 1), std::move(values), room), 2);
        if (edited) more.front().insert(more.front().begin(), Run{0, "*", Role::head, ""});
        owners.insert(owners.end(), more.size(), field);
        append(lines, std::move(more));
    };
    for (const std::string& f : fields) {
        add(f, name_of(f), value_lines(f, inner - 2 - room), shown_.edited.contains(f));
        const std::string opened = f == "status" && shown_.count == 1 ? card_text(shown_.card, "opened") : "";
        if (opened.empty()) continue;
        const int done = static_cast<int>(percent_read(shown_.card));
        add("", tr("Read"), paragraphs(bar(done, 100, 10) + " " + std::to_string(done) + "%, " + clipped(opened, 10), inner - 2 - room), false);
    }
    return box(title, lines, w, owners);
}

Lines CardWindow::file_lines(int w) const {
    Lines out;
    for (const Json& f : shown_.card["files"]) {
        std::vector<Value> about;
        const std::string kind = f["type"];
        if (!kind.empty()) about.push_back({to_utf8(upper(from_utf8(kind))), &f == &shown_.card["files"][0] ? links(shown_.card, "format")[0].query : ""});
        about.push_back({short_size(f["size"].get<std::int64_t>()), ""});
        if (const auto drm = f.find("drm"); drm != f.end() && *drm == true) about.push_back({tr("protected (DRM)"), ""});
        append(out, flow(about, w));
        for (const Json& place : f["locations"]) {
            const Location l = location_of(place);
            const std::string gone = file_exists(path_of(l.path)) ? "" : tr("[missing] ");
            append(out, path_lines(gone + printable(l.path) + (l.member.empty() ? "" : ": " + printable(l.member)), w));
        }
    }
    return out;
}

std::vector<CardWindow::Column> CardWindow::columns(int w) const {
    const bool two = w >= two_columns;
    const int room = w - 2 - (two ? 1 : 0);             // a column for the scroll bar, one on the left
    const int first = two ? room * 2 / 5 : room, second = two ? room - first : room;
    std::vector<Column> out = {{1, first, fields_box(tr("The book"), facts, first)}};
    const auto append_rows = [](Rows& to, Rows rows) {
        to.insert(to.end(), std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
    };
    const auto add = [&](Column& column, Rows rows) { append_rows(column.rows, std::move(rows)); };
    add(out[0], fields_box(tr("My notes"), own, first));
    Lines files;
    if (shown_.count == 1) {
        files = file_lines(first - 4);
    } else {
        for (const std::string& t : shown_.titles) append(files, labelled("-", paragraphs(t, first - 6), 2));
        const int more = shown_.count - static_cast<int>(shown_.titles.size());
        if (more > 0) append(files, paragraphs(filled(tr("and %d more"), {more}), first - 4, Role::dim));
    }
    const auto& text = shown_.values.at("annotation");
    Lines about = text && text->empty() ? paragraphs(tr("Enter - write it, Ctrl+D - look for it online"), second - 4, Role::dim) : value_lines("annotation", second - 4);
    Rows annotation = box((shown_.edited.contains("annotation") ? "* " : "") + field_title("annotation"), about, second, {"annotation"}, true);
    const auto& short_text = shown_.values.at("ai");
    const Json assessment = shown_.count == 1 ? assessment_of(shown_.card) : Json::object();
    Rows opinion = box(field_title("ai"),
                       !assessment.empty() ? opinion_lines(assessment, second - 4)
                                           : paragraphs(!short_text ? tr("<different>") : short_text->empty() ? tr("Enter - copy a request for an AI chat") : *short_text,
                                                        second - 4, Role::dim),
                       second, {"ai"}, true);
    append_rows(annotation, std::move(opinion));
    Rows last = box(shown_.count == 1 ? tr("File") : tr("Books"), files, first, {});
    if (two) {
        add(out[0], std::move(last));
        out.push_back({1 + first + 1, second, std::move(annotation)});
    } else {
        add(out[0], std::move(annotation));
        add(out[0], std::move(last));
    }
    return out;
}

// ---------------------------------------------------------------- drawing
void CardWindow::draw() {
    Ui& ui = app_.ui;
    const int w = ui.width(), h = ui.height();
    ui.screen.clear(ui.palette[Role::text]);
    columns_ = columns(std::max(w, 24));
    rows_ = std::max(1, h - 2);
    int total = 0;
    for (const Column& c : columns_) total = std::max(total, static_cast<int>(c.rows.size()));
    if (std::exchange(follow_, false)) {
        const Span s = spans().at(field_);
        const int first = s.first <= 1 ? 0 : s.first;
        if (first < top_ || s.last - first >= rows_) {
            top_ = first;
        } else if (s.last >= top_ + rows_) {
            top_ = s.last - rows_ + 1;
        }
    }
    top_ = std::clamp(top_, 0, std::max(0, total - rows_));
    for (const Column& c : columns_) {
        for (int i = 0; i < rows_ && top_ + i < static_cast<int>(c.rows.size()); ++i) {
            const BoxRow& row = c.rows[static_cast<std::size_t>(top_ + i)];
            const bool active = row.field == field_;
            Line line = row.line;
            if (active && row.is_long) {
                for (std::size_t k = 0; k < line.size() && (row.edge || k < 2); ++k) line[k].role = Role::head;
                ui.put_line(c.x, 1 + i, line, c.w);
            } else if (active) {
                ui.fill(c.x + 1, 1 + i, c.w - 2, Role::selected);
                ui.put_line(c.x, 1 + i, {line.begin(), line.begin() + 2}, c.w);     // the frame keeps its colour
                ui.put_line(c.x, 1 + i, {line.begin() + 2, line.end()}, c.w - 1, true);
            } else {
                ui.put_line(c.x, 1 + i, line, c.w);
            }
        }
    }
    ui.scroll_bar(w - 1, 1, rows_, top_, total);
    ui.fill(0, 0, w, Role::status);
    const std::string title = shown_.count == 1 ? tr("Book card") : filled(tr("Card: %d books"), {shown_.count});
    const int used = ui.put(1, 0, title, Role::status_strong, w - 2);
    const std::string note = tr("* edited by you");
    if (!shown_.edited.empty() && used + text_width(note) + 4 <= w) ui.put(w - text_width(note) - 1, 0, note, Role::status);
    draw_keys(h - 1);
}

// The line with keys; they can be clicked too.
void CardWindow::draw_keys(int y) {
    struct Hint {
        std::string key, label, name;
    };
    std::vector<Hint> hints = {{"Esc", tr("Back"), "Esc"}, {"Enter", tr("Edit"), "Enter"}, {"F", tr("Filter"), "f"}};
    if (shown_.count == 1) hints.push_back({"F5", tr("Cover"), "F5"});
    hints.push_back({"Ctrl+D", tr("Look online"), "C-d"});
    hints.push_back({"F6", tr("Status"), "F6"});
    hints.push_back({"F7", tr("Rating"), "F7"});
    hints.push_back({"Ctrl+P", tr("Ask AI"), "C-p"});
    hints.push_back({"Ctrl+V", tr("Answer"), "C-v"});
    hints.push_back({"Del", tr("As in the file"), "Del"});
    Ui& ui = app_.ui;
    ui.fill(0, y, ui.width(), Role::status);
    keys_.clear();
    int x = 1;
    for (const Hint& hint : hints) {
        const int w = text_width(hint.key) + 1 + text_width(hint.label);
        if (x + w > ui.width()) break;
        ui.put(x, y, hint.key, Role::status_strong);
        ui.put(x + text_width(hint.key) + 1, y, hint.label, Role::status);
        keys_.push_back({x, x + w, hint.name});
        x += w + 2;
    }
}

}  // namespace dorli
