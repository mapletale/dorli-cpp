#include "panels.h"

#include <algorithm>

#include "ai.h"
#include "app.h"
#include "card_window.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

const std::vector<std::pair<std::string, const char*>>& groups() {
    static const std::vector<std::pair<std::string, const char*>> all = {
        {"virtual", to_translate("Virtual libraries")}, {"tags", to_translate("Tags")},
        {"genres", to_translate("Genres")},             {"author", to_translate("Authors")},
        {"series", to_translate("Series")},             {"lang", to_translate("Languages")},
        {"format", to_translate("Formats")},            {"status", to_translate("Status")},
        {"rating", to_translate("Rating")}};
    return all;
}

std::string value_text(const std::string& group, const std::string& value) {
    if (group == "status") return status_name(value);
    if (group == "rating") return stars(std::atoi(value.c_str()));
    return group == "format" ? to_utf8(upper(from_utf8(value))) : value;
}

}  // namespace

// ---------------------------------------------------------------- on the left
void Browser::load(const std::vector<const Row*>& books) {
    books_ = books;
    counted_ = false;
}

void Browser::count() {
    if (counted_) return;
    counted_ = true;
    data_ = categories(books_);
    virtual_.clear();
    for (const auto& v : app_.library.virtual_libraries()) {
        const RowTest test = compile_query(v.query);
        int n = 0;
        for (const auto& row : app_.library.rows()) n += !test || test(row.second);
        virtual_[v.name] = n;
    }
    build();
}

void Browser::build() {
    entries_.clear();
    for (const auto& [group, title] : groups()) {
        std::vector<Entry> values;
        if (group == "virtual") {
            values.push_back({group, false, tr("All books"), static_cast<int>(app_.library.rows().size()), ""});
            for (const auto& v : app_.library.virtual_libraries()) values.push_back({group, false, v.name, virtual_[v.name], v.name});
        }
        for (const Categories& c : data_) {
            if (c.field != group) continue;
            for (const Category& v : c.values) values.push_back({group, false, value_text(group, v.value), v.books, v.query});
        }
        if (values.empty()) continue;
        entries_.push_back({group, true, tr(title), std::nullopt, ""});
        if (group != "virtual") entries_.back().count = static_cast<int>(values.size());
        if (open_.contains(group)) entries_.insert(entries_.end(), values.begin(), values.end());
    }
    at_ = std::clamp(at_, 0, static_cast<int>(entries_.size()) - 1);
}

void Browser::draw(int y, int h, int w, bool active) {
    count();
    y_ = y;
    h_ = std::max(1, h);
    const int total = static_cast<int>(entries_.size());
    top_ = std::max({at_ - h_ + 1, std::min({top_, at_, std::max(0, total - h_)}), 0});
    Ui& ui = app_.ui;
    for (int i = 0; i < h; ++i) {
        ui.fill(0, y + i, w, Role::text);
        ui.put(w - 1, y + i, "│", Role::dim);
        if (top_ + i >= total) continue;
        const Entry& e = entries_[static_cast<std::size_t>(top_ + i)];
        const bool on = active && top_ + i == at_;
        ui.fill(0, y + i, w - 1, on ? Role::selected : Role::text);
        const std::string count = e.count ? std::to_string(*e.count) : "";
        const int room = w - 3 - static_cast<int>(count.size());
        if (e.heading) {
            ui.put(1, y + i, shortened((open_.contains(e.group) ? "- " : "+ ") + e.text, room), on ? Role::selected : Role::link, room);
        } else {
            const bool used = e.group == "virtual" ? e.query == app_.settings.virtual_library
                                                   : app_.query().find(e.query) != std::string::npos;
            if (used) ui.put(1, y + i, ">", on ? Role::selected : Role::mark);
            ui.put(3, y + i, shortened(e.text, room - 2), on ? Role::selected : Role::text, room - 2);
        }
        ui.put(w - 2 - static_cast<int>(count.size()), y + i, count, on ? Role::selected : Role::dim);
    }
}

void Browser::toggle(const std::string& group) {
    if (!open_.erase(group)) open_.insert(group);
    build();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].group == group && entries_[i].heading) at_ = static_cast<int>(i);
    }
}

// Enter: only these books. Space: one more condition, or the end of it.
void Browser::choose(bool add) {
    const Entry e = entries_[static_cast<std::size_t>(at_)];
    if (e.heading) {
        toggle(e.group);
    } else if (e.group == "virtual") {
        app_.open_virtual(e.query);
    } else {
        app_.apply_filter(e.query, add);
    }
}

bool Browser::handle(const Event& e) {
    count();
    const int last = static_cast<int>(entries_.size()) - 1;
    if (e.is("Up") || e.is("Down")) {
        at_ += e.is("Down") ? 1 : -1;
    } else if (e.is("PgUp") || e.is("PgDn")) {
        at_ += e.is("PgDn") ? h_ : -h_;
    } else if (e.is("Home") || e.is("End")) {
        at_ = e.is("Home") ? 0 : last;
    } else if (e.is("Enter") || e.is(" ") || e.is("Ins")) {
        choose(!e.is("Enter"));
    } else if (e.is("Left") || e.is("Right")) {
        const std::string group = entries_[static_cast<std::size_t>(at_)].group;
        if (open_.contains(group) == e.is("Left")) toggle(group);
    } else {
        return false;
    }
    at_ = std::clamp(at_, 0, std::max(0, static_cast<int>(entries_.size()) - 1));
    return true;
}

void Browser::click(int y) {
    count();
    const int i = top_ + y - y_;
    if (i < 0 || i >= static_cast<int>(entries_.size())) return;
    at_ = i;
    choose(false);
}

// ---------------------------------------------------------------- on the right
BookPanel::Parts BookPanel::parts(const Json& card, const Row& row, int w, int h) const {
    Parts out;
    out.head = paragraphs(printable(card_text(card, "title")), w, Role::head);
    if (out.head.size() > 3) out.head.resize(3);
    Lines authors = flow(links(card, "authors"), w);
    if (authors.size() > 2) authors.resize(2);
    if (!authors.front().empty()) append(out.head, std::move(authors));

    const auto field = [&](const std::string& name, const std::vector<Value>& values) {
        const std::string label = field_title(name) + ": ";
        const int room = std::min(text_width(label), w / 2);
        return labelled(clipped(label, room), flow(values, w - room), room);
    };
    std::vector<Value> series = links(card, "series");
    if (!series.empty()) {
        if (const std::string n = card_text(card, "number"); !n.empty()) series.push_back({"#" + printable(n), ""});
        append(out.body, field("series", series));
    }
    // These speak for themselves: 1961, en, EPUB, Faber.
    for (const auto& names : {std::vector<std::string>{"year", "lang", "format", "publisher"}, {"status", "rating"}}) {
        std::vector<Value> values;
        for (const std::string& n : names) {
            for (Value& v : links(card, n)) values.push_back(std::move(v));
        }
        if (!values.empty()) append(out.body, flow(values, w));
    }
    if (const auto values = links(card, "ai"); !values.empty()) append(out.body, field("ai", values));
    if (row.notes > 0) append(out.body, paragraphs(filled(tr("Notes: %d"), {row.notes}), w, Role::dim));
    for (const auto& [title, name] : {std::pair{tr("Annotation"), "annotation"}, {tr("Comment on the book"), "note"}}) {
        const std::string text = card_text(card, name);
        if (text.empty()) continue;
        out.body.emplace_back();
        append(out.body, paragraphs(title, w, Role::section));
        append(out.body, paragraphs(text, w));
    }
    if (const Json a = assessment_of(card); a.contains("verdict")) {
        out.body.emplace_back();
        append(out.body, paragraphs(tr("AI opinion"), w, Role::section));
        append(out.body, paragraphs(printable(a["verdict"].get<std::string>()), w));
    }
    for (const char* name : {"genres", "tags"}) {
        const auto values = links(card, name);
        if (!values.empty()) append(out.foot, field(name, values));
    }
    if (card_list(card, "tags").empty()) append(out.foot, paragraphs(tr("No tags yet: Ctrl+T"), w, Role::dim));
    const auto most = static_cast<std::size_t>(std::max(1, h / 2 - 2));
    if (out.foot.size() > most) {       // a small window; the card shows them all
        out.foot.resize(most - 1);
        out.foot.push_back({{0, tr("More tags are in the card"), Role::dim, ""}});
    }
    return out;
}

void BookPanel::draw(int x, int y, int w, int h, bool active) {
    Ui& ui = app_.ui;
    for (int i = 0; i < h; ++i) {
        ui.fill(x, y + i, w, Role::text);
        ui.put(x, y + i, "│", Role::dim);
    }
    places_.clear();
    links_.clear();
    button_y_ = -1;
    const Row* row = app_.selected();
    const Json* card = app_.selected_card();
    if (!row || !card) return;
    if (book_ != row->id) {
        book_ = row->id;
        top_ = 0;
        at_.reset();
    }
    x += 2;
    w -= 4;
    const Parts p = parts(*card, *row, w, h);
    room_ = std::max(1, h - static_cast<int>(p.head.size() + p.foot.size()) - 3);
    const int total = static_cast<int>(p.body.size());
    const auto collect = [&](const Lines& lines, bool scrolled) {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            for (const Run& r : lines[i]) {
                if (!r.query.empty()) links_.push_back({r.query, scrolled ? std::optional(static_cast<int>(i)) : std::nullopt});
            }
        }
    };
    collect(p.head, false);
    collect(p.body, true);
    collect(p.foot, false);
    std::string chosen;
    if (at_ && *at_ >= links_.size()) at_.reset();
    if (at_) {
        const Link& link = links_[*at_];
        chosen = link.query;
        if (follow_ && link.row) top_ = std::max(*link.row - room_ + 1, std::min(top_, *link.row));
    }
    follow_ = false;
    top_ = std::clamp(top_, 0, std::max(0, total - room_));
    const Line rule = {{0, repeated("─", w), Role::dim, ""}};
    Lines lines = p.head;
    lines.push_back(rule);
    for (int i = 0; i < room_; ++i) lines.push_back(top_ + i < total ? p.body[static_cast<std::size_t>(top_ + i)] : Line{});
    lines.push_back(rule);
    append(lines, p.foot);
    for (int i = 0; i < std::min(h - 1, static_cast<int>(lines.size())); ++i) {
        const Line& line = lines[static_cast<std::size_t>(i)];
        ui.put_line(x, y + i, line, w, false, app_.query(), active ? chosen : "");
        places_.push_back({x, y + i, line});
    }
    ui.scroll_bar(x + w + 1, y + static_cast<int>(p.head.size()) + 1, room_, top_, total);
    button_y_ = y + h - 1;
    const Role role = active && !at_ ? Role::button_selected : Role::button;
    ui.fill(x - 1, button_y_, w + 3, role);
    const std::string text = clipped("[ " + tr("Open the card") + "  F4 ]", w);
    ui.put(x + (w - text_width(text)) / 2, button_y_, text, role, w);
}

bool BookPanel::handle(const Event& e) {
    if (e.is("Up") || e.is("Down")) {
        scroll(e.is("Down") ? 1 : -1);
    } else if (e.is("PgUp") || e.is("PgDn")) {
        scroll(e.is("PgDn") ? room_ - 1 : 1 - room_);
    } else if (e.is("Home") || e.is("End")) {
        top_ = e.is("Home") ? 0 : 1 << 20;
    } else if (e.is("Left") || e.is("Right")) {
        // The button is one more place in the circle of links.
        const std::size_t n = links_.size() + 1, now = at_.value_or(links_.size());
        const std::size_t next = (now + (e.is("Right") ? 1 : n - 1)) % n;
        at_ = next == links_.size() ? std::nullopt : std::optional(next);
        follow_ = true;
    } else if (e.is("Enter") && !at_) {
        app_.open_card();
    } else if ((e.is("Enter") || e.is(" ")) && at_ && *at_ < links_.size()) {
        app_.apply_filter(std::string(links_[*at_].query), e.is(" "));
    } else {
        return false;
    }
    return true;
}

void BookPanel::click(int x, int y) {
    if (y == button_y_) {
        app_.open_card();
        return;
    }
    for (const Place& p : places_) {
        if (p.y != y) continue;
        if (const std::string query = link_at(p.line, x - p.x); !query.empty()) {
            app_.apply_filter(query);
            return;
        }
    }
}

}  // namespace dorli
