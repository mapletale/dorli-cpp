// The commands of the menus.
#include <algorithm>
#include <chrono>

#include "app.h"
#include "books.h"
#include "card_window.h"
#include "help.h"
#include "notes.h"
#include "sha256.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

struct Sort {
    const char *key, *title;
};
constexpr Sort sorts[] = {{"author", to_translate("Author")},     {"title", to_translate("Title")},
                          {"series", to_translate("Series")},     {"format", to_translate("Format")},
                          {"percent", to_translate("Percent read")}, {"status", to_translate("Status")},
                          {"rating", to_translate("Rating")},     {"year", to_translate("Year")},
                          {"added", to_translate("Date added")},  {"opened", to_translate("Last opened")}};
const std::vector<std::string> statuses = {"new", "reading", "finished", "paused"};

std::string name_of(const std::string& authors, const std::string& title) {
    return (authors.empty() ? "" : authors + " - ") + title;
}

std::string one_line(std::string_view text) { return to_utf8(join(split_words(from_utf8(text)), U" ")); }

}  // namespace

std::string reason_text(const std::string& text) {
    constexpr std::string_view damaged = "damaged file: ";
    if (text.starts_with(damaged)) return filled(tr("damaged file: %s"), {tr(text.substr(damaged.size()))});
    return tr(text);
}

// ---------------------------------------------------------------- finding books
void App::cmd_scan() {
    if (!library.folders().empty() || ask_folder()) scan();
}

bool App::ask_folder() {
    const std::string title = tr("Folder with books");
    const auto path = ui.choose_file(title, last_folder_, true);
    if (!path) return false;
    last_folder_ = *path;
    const std::string name = utf8_of(*path);
    const int texts = ui.ask(title,
                             filled(tr("%s\nTake text files too (TXT, HTML, Markdown)? Answer No if the folder has many files "
                                       "that are not books."),
                                    {printable(name)}),
                             {to_translate("&Yes"), to_translate("&No")});
    if (texts < 0) return false;
    library.set_folder({name, texts == 0});
    return true;
}

std::optional<Path> App::ask_file(const std::string& title, const std::function<bool(const std::string&)>& accept) {
    const auto path = ui.choose_file(title, last_folder_, false, accept);
    if (path) last_folder_ = path->parent_path();
    return path;
}

void App::cmd_folders() {
    std::size_t at = 0;
    while (true) {
        const auto folders = library.folders();
        std::vector<Ui::Item> items;
        for (const Folder& f : folders) items.push_back({printable(f.path) + (f.texts ? "" : tr("  (without text files)"))});
        items.push_back({tr("Add a folder..."), true});
        const auto i = ui.choose(tr("Folders to scan"), items, at, tr("Enter - change, Esc - back"));
        if (!i) return;
        at = *i;
        if (at == folders.size()) {
            if (ask_folder() && ui.confirm(tr("Folders to scan"), tr("Scan the folders now?"))) return scan();
            continue;
        }
        const Folder& f = folders[at];
        const int what = ui.ask(printable(f.path), tr("The books already found stay in the library in any case."),
                                {to_translate("&Text files on/off"), to_translate("&Stop scanning it"), to_translate("&Cancel")});
        if (what == 0) library.set_folder({f.path, !f.texts});
        if (what == 1) library.drop_folder(f.path);
    }
}

void App::scan() {
    using Clock = std::chrono::steady_clock;
    const std::string title = tr("Scanning");
    Scanner scanner(library);
    Clock::time_point drawn{};
    std::size_t checked = 0;
    scanner.run([&](const Scanner::Progress& p) {
        checked = p.done;
        if (Clock::now() - drawn < std::chrono::milliseconds(100)) return true;
        ui.progress(filled(tr("Scanning, new books: %d"), {scanner.added}), printable(p.path), p.done, p.total);
        drawn = Clock::now();
        const auto e = ui.poll();
        if (!e || !e->is("Esc")) return true;
        library.commit();
        return !ui.confirm(title, tr("Stop scanning? The books already found stay in the library."));
    });
    if (scanner.complete) ++checked;
    reload();
    ask_changed(scanner);
    reload();
    std::string text = (scanner.complete ? tr("Scanning finished.") : tr("Scanning was stopped.")) + "\n\n" +
                       filled(tr("New books: %d"), {scanner.added});
    if (scanner.known > 0) text += "\n" + filled(tr("Moved, copied or updated: %d"), {scanner.known});
    if (scanner.missing > 0) text += "\n" + filled(tr("Books without a file: %d"), {scanner.missing});
    if (!scanner.problems.empty()) text += "\n" + filled(tr("Could not be read: %d (the list is next)"), {scanner.problems.size()});
    ui.message(title, text);
    show_problems(scanner.problems);
    keep_books(scanner.books);
}

// Files with new contents: does the card move over, or is it another book?
void App::ask_changed(Scanner& scanner) {
    bool all = false;
    const auto changed = scanner.changed;
    for (std::size_t n = 0; n < changed.size(); ++n) {
        const auto& c = changed[n];
        int what = 0;
        if (!all) {
            std::vector<const char*> buttons = {to_translate("&Same book"), to_translate("&Another book"), to_translate("&Later")};
            if (n + 1 < changed.size()) buttons.push_back(to_translate("Same for a&ll"));
            what = ui.ask(tr("The file has changed"),
                          filled(tr("%s\n%s\n\nIs it a new version of the same book? Its card and the place in it will be kept."),
                                 {printable(c.title), printable(c.location.path)}),
                          buttons);
            all = what == 3;
        }
        if (what == 0 || what == 1 || all) scanner.resolve(c, what != 1);
    }
}

void App::show_problems(const std::vector<Scanner::Problem>& problems) {
    if (problems.empty()) return;
    std::string text;
    for (const auto& p : problems) {
        text += (text.empty() ? "" : "\n") + std::string("## ") + clipped_left(printable(p.path), ui.width() - 10) + "\n   " + reason_text(p.reason);
    }
    ui.view_text(filled(tr("Could not be read: %d"), {problems.size()}), text);
}

void App::cmd_add() {
    const auto path = ask_file(tr("Add a book"), [](const std::string& name) { return is_wanted(name); });
    if (!path) return;
    last_folder_ = path->parent_path();
    keep_books(add_file(*path));
}

std::vector<std::string> App::add_file(const Path& path) {
    Scanner scanner(library);
    try {
        scanner.add_file(path);
    } catch (const BookError& e) {
        ui.message(tr("Add a book"), printable(utf8_of(path)) + "\n" + reason_text(e.what()), true);
        return {};
    }
    ask_changed(scanner);
    if (!scanner.books.empty()) set_query("");
    reload(scanner.books.empty() ? "" : scanner.books.back());
    show_problems(scanner.problems);
    if (const int n = scanner.added + scanner.restored; n > 0) {
        say(filled(tr("Added: %d"), {n}));
    } else if (scanner.known > 0) {
        say(tr("This book is already in the library"));
    }
    return scanner.books;
}

// Shows where the file of the selected book is now.
void App::cmd_locate() {
    if (!selected()) return;
    const std::string id = selected()->id, title = tr("Where is the file");
    const auto card = library.get(id);
    if (!card) throw LibraryError("the card cannot be read");
    // The search begins where the file was the last time.
    Path start = last_folder_;
    for (const Location& l : locations_of(*card)) {
        if (const Path folder = path_of(l.path).parent_path(); file_exists(folder)) start = folder;
    }
    const auto path = ui.choose_file(title, start, false, [](const std::string& name) { return is_wanted(name); });
    if (!path) return;
    last_folder_ = path->parent_path();
    std::set<std::string> known;
    for (const Json& f : (*card)["files"]) known.insert(f["sha256"].get<std::string>());

    const std::string name = utf8_of(*path);
    const FileStamp stamp = file_stamp(*path);
    struct Found {
        std::string member, sha;
        BookFile book;
    };
    std::optional<Found> same, other;
    int others = 0;
    try {
        each_book(*path, [&](const std::string& member, const BookFile& book) {
            std::string sha = sha256(book.data);
            if (known.contains(sha)) {
                same = {member, sha, {book.name, std::string()}};
                library.add({}, sha, static_cast<std::int64_t>(book.data.size()), {name, member, stamp.size, stamp.time});
                return true;
            }
            if (others++ == 0) other = {member, std::move(sha), book};
            return false;
        });
        if (same) {
            say(tr("The file is found"));
            keep_books({id});
        } else if (others != 1 || !library.find_sha(other->sha).empty()) {
            ui.message(title, tr("This is the file of another book."), true);
        } else {
            const BookInfo info = read_facts(*path, other->member, other->book);
            if (ui.confirm(title, tr("The contents of this file are different. Is it a new version of the same book?"), false)) {
                library.replace_contents(id, (*card)["files"][0]["sha256"], info, other->sha,
                                         static_cast<std::int64_t>(other->book.data.size()),
                                         {name, other->member, stamp.size, stamp.time});
                keep_books({id});
            }
        }
    } catch (const BookError& e) {
        ui.message(title, printable(name) + "\n" + reason_text(e.what()), true);
    }
    reload(id);
}

void App::cmd_reread() {
    const auto ids = targets();
    std::size_t done = 0;
    for_each_book(tr("Facts from the file again"), ids, [&](const std::string& id) {
        const auto card = library.get(id);
        if (!card) return;
        // The original first: calibre may have written new facts beside it.
        auto places = locations_of(*card);
        std::stable_partition(places.begin(), places.end(), [&](const Location& l) { return !library.is_own(l.path); });
        for (const Location& l : places) {
            std::optional<BookInfo> info;
            try {
                const Path path = path_of(l.path);
                info = read_facts(path, l.member, read_book(path, l.member));
            } catch (const std::exception&) {       // the next copy of the book may be good
                continue;
            }
            library.refresh(id, *info, ids.size() > 1);
            ++done;
            return;
        }
    });
    say(filled(tr("Read again: %d of %d"), {done, ids.size()}), done < ids.size());
}

// ---------------------------------------------------------------- the card and its fields
void App::open_card() {
    const auto ids = targets();
    if (ids.empty()) return;
    const std::string query = CardWindow(*this, ids).run();
    if (query.empty()) return;
    focus_ = Focus::list;
    marks_.clear();
    set_query(query);
}

void App::cmd_about_book() {
    if (selected()) CardWindow(*this, {selected()->id}).edit("note");
}

void App::show_cover(const std::string& id) {
    const auto card = library.get(id);
    std::optional<Picture> found;
    for (const Location& l : card ? locations_of(*card) : std::vector<Location>{}) {
        try {
            const BookFile book = read_book(path_of(l.path), l.member);
            found = read_cover(book.name, book.data);
        } catch (const std::exception&) {       // a missing or damaged file: the next copy
        }
        if (found) break;
    }
    if (!found) {
        ui.message(tr("Cover"), tr("This book has no cover, or its file is missing."));
        return;
    }
    const Path file = library.cards().root() / "covers" / path_of(id + "." + found->extension);
    write_atomic(disk_, file, found->data, false);
    if (ui.desktop.open(file)) {
        say(tr("The cover is opened in another program"));
    } else {
        ui.message(tr("Cover"), filled(tr("No program to show pictures was found. The cover is saved to the file:\n%s"), {printable(utf8_of(file))}));
    }
}

std::optional<std::string> App::ask_status(const std::string& now) {
    std::vector<Ui::Item> items;
    for (const std::string& s : statuses) items.push_back({status_name(s)});
    const auto at = static_cast<std::size_t>(std::find(statuses.begin(), statuses.end(), now) - statuses.begin());
    const auto i = ui.choose(tr("Status"), items, at < statuses.size() ? at : 0);
    return i ? std::optional(statuses[*i]) : std::nullopt;
}

std::optional<int> App::ask_rating(int now) {
    std::vector<Ui::Item> items = {{tr("No rating")}};
    for (int n = 1; n <= 5; ++n) items.push_back({stars(n)});
    const auto i = ui.choose(tr("Rating"), items, static_cast<std::size_t>(std::clamp(now, 0, 5)));
    return i ? std::optional(static_cast<int>(*i)) : std::nullopt;
}

void App::cmd_status() {
    const auto ids = targets();
    if (ids.empty()) return;
    const auto status = ask_status(selected() ? selected()->status : "");
    if (!status) return;
    change_cards(ids, [&](Json& card) { return std::exchange(card["status"], *status) != *status; });
}

void App::cmd_rating() {
    const auto ids = targets();
    if (ids.empty()) return;
    const auto rating = ask_rating(selected() ? selected()->rating : 0);
    if (!rating) return;
    change_cards(ids, [&](Json& card) { return std::exchange(card["rating"], *rating) != *rating; });
}

// ---------------------------------------------------------------- tags
void App::cmd_tags() {
    const auto ids = targets();
    if (ids.empty()) return;
    std::vector<std::string> names;                 // stay on the list until it is closed, used or not
    for (const Categories& c : categories(library.find(""))) {
        if (c.field != "tags") continue;
        for (const Category& v : c.values) names.push_back(v.value);
    }
    const auto by_name = [](const std::string& a, const std::string& b) { return std::pair(fold(a), a) < std::pair(fold(b), b); };
    std::sort(names.begin(), names.end(), by_name);
    std::map<std::string, std::size_t> have;        // how many of the books have the tag
    const auto count = [&] {
        have.clear();
        for (const std::string& id : ids) {
            const auto row = library.rows().find(id);
            if (row == library.rows().end()) continue;
            const std::string& tags = row->second.tags;
            for (std::size_t i = 0; i < tags.size();) {
                const std::size_t end = std::min(tags.find('\n', i), tags.size());
                ++have[tags.substr(i, end - i)];
                i = end + 1;
            }
        }
    };
    count();
    const auto on = [&](const std::string& tag) {
        const auto n = have.find(tag);
        return n == have.end() ? 0 : n->second == ids.size() ? 2 : 1;
    };
    ui.check_list(
        ids.size() > 1 ? filled(tr("Tags: %d books"), {ids.size()}) : tr("Tags"),
        [&] {
            std::vector<Ui::Mark> out;
            for (const std::string& t : names) out.push_back({on(t) == 2 ? "√" : on(t) == 1 ? "~" : " ", t});
            return out;
        },
        [&](std::size_t i) {
            const std::string tag = names[i];
            const bool all = on(tag) == 2;
            change_cards(ids, [&](Json& card) { return all ? rename_tag(card, tag, "") : add_tag(card, tag); });
            count();
            return false;
        },
        [&](const std::string& tag) {
            change_cards(ids, [&](Json& card) { return add_tag(card, tag); });
            names.insert(std::upper_bound(names.begin(), names.end(), tag, by_name), tag);
            count();
        },
        tr("Type a new tag or a part of a name. Enter - on/off, Esc - done"));
}

// Renames a tag in the whole library, or takes it away.
void App::cmd_all_tags() {
    std::size_t at = 0;
    while (true) {
        std::vector<Category> tags;
        for (const Categories& c : categories(library.find(""))) {
            if (c.field == "tags") tags = c.values;
        }
        if (tags.empty()) {
            ui.message(tr("Tags"), tr("There are no tags yet. Ctrl+T adds them to a book."));
            return;
        }
        std::vector<Ui::Item> items;
        for (const Category& t : tags) items.push_back({t.value + "  (" + std::to_string(t.books) + ")"});
        const auto i = ui.choose(tr("Tags of the library"), items, at, tr("Enter - rename or remove, Esc - back"), true);
        if (!i) return;
        at = *i;
        const std::string tag = tags[at].value;
        std::vector<std::string> ids;
        for (const auto& [id, row] : library.rows()) {
            if (("\n" + row.tags + "\n").find("\n" + tag + "\n") != std::string::npos) ids.push_back(id);
        }
        const int what = ui.ask(tag, filled(tr("Books with this tag: %d"), {ids.size()}),
                                {to_translate("&Rename"), to_translate("&Delete the tag"), to_translate("&Cancel")}, 2);
        if (what == 1) change_cards(ids, [&](Json& card) { return rename_tag(card, tag, ""); });
        if (what != 0) continue;
        const auto typed = ui.prompt(tag, tr("New name (a name that exists joins the two tags):"), tag);
        std::string name = typed.value_or("");
        std::replace(name.begin(), name.end(), ';', ' ');
        name = one_line(name);
        if (!name.empty() && name != tag) change_cards(ids, [&](Json& card) { return rename_tag(card, tag, name); });
    }
}

// ---------------------------------------------------------------- virtual libraries
void App::cmd_virtual() {
    const auto found = library.virtual_libraries();
    std::vector<Ui::Item> items = {{tr("All books") + "  (" + std::to_string(library.rows().size()) + ")"}};
    std::size_t now = 0;
    for (const auto& v : found) {
        if (v.name == settings.virtual_library) now = items.size();
        items.push_back({v.name + "  (" + std::to_string(library.find(v.query).size()) + ")"});
    }
    items.push_back({tr("New from tags..."), true});
    items.push_back({tr("New from a search..."), true});
    if (!found.empty()) items.push_back({tr("Change or delete..."), true});
    const auto i = ui.choose(tr("Virtual libraries"), items, now, tr("Enter - open, Esc - back"));
    if (!i) return;
    if (*i <= found.size()) return open_virtual(*i == 0 ? "" : found[*i - 1].name);
    if (*i == found.size() + 1) return virtual_from_tags();
    if (*i == found.size() + 2) return edit_virtual("", "", query_);
    std::vector<Ui::Item> names;
    for (const auto& v : found) names.push_back({v.name});
    const auto j = ui.choose(tr("Change or delete"), names);
    if (!j) return;
    const auto& v = found[*j];
    const int what = ui.ask(v.name, v.query, {to_translate("C&hange"), to_translate("&Delete"), to_translate("&Cancel")});
    if (what == 0) edit_virtual(v.name, v.name, v.query);
    if (what == 1) {                        // only the saved search: the books stay
        library.drop_virtual(v.name);
        reload();
    }
}

void App::virtual_from_tags() {
    std::vector<std::string> tags, chosen;
    std::set<std::string> seen;
    for (const Categories& c : categories(library.find(""))) {
        if (c.field != "tags" && c.field != "genres") continue;
        for (const Category& v : c.values) {
            if (seen.insert(fold(v.value)).second) tags.push_back(v.value);
        }
    }
    if (tags.empty()) {
        ui.message(tr("Virtual libraries"), tr("There are no tags yet. Ctrl+T adds them to a book."));
        return;
    }
    const auto is_chosen = [&](const std::string& t) { return std::find(chosen.begin(), chosen.end(), t) != chosen.end(); };
    ui.check_list(
        tr("Books with any of the tags"),
        [&] {
            std::vector<Ui::Mark> out;
            for (const std::string& t : tags) out.push_back({is_chosen(t) ? "√" : " ", t});
            return out;
        },
        [&](std::size_t i) {
            if (is_chosen(tags[i])) {
                std::erase(chosen, tags[i]);
            } else {
                chosen.push_back(tags[i]);
            }
            return false;
        },
        {}, tr("Enter - on/off, letters - filter, Esc - done"));
    if (chosen.empty()) return;
    std::string name, query;
    for (const std::string& t : chosen) {
        name += (name.empty() ? "" : ", ") + t;
        query += (query.empty() ? "" : " OR ") + exact_query("tag", t);
    }
    edit_virtual("", clipped(name, 40), query);
}

void App::edit_virtual(const std::string& old, const std::string& name, const std::string& query) {
    const auto got = ui.form(tr("Virtual library"),
                             {{tr("Name:"), name}, {tr("Books that match the search (F1 on the list explains):"), query}}, 70);
    if (!got) return;
    const std::string fresh = one_line(got->front());
    if (fresh.empty()) return;
    const auto all = library.virtual_libraries();
    if (fresh != old && std::any_of(all.begin(), all.end(), [&](const auto& v) { return v.name == fresh; }) &&
        !ui.confirm(fresh, tr("There is already a virtual library with this name. Replace it?"), false)) {
        return;
    }
    library.set_virtual({fresh, to_utf8(strip(from_utf8(got->back())))}, old);
    open_virtual(fresh);
}

// ---------------------------------------------------------------- taking books out and back
void App::cmd_remove() {
    const auto ids = targets();
    if (ids.empty()) return;
    const std::string what = ids.size() == 1 ? library.rows().at(ids.front()).title : filled(tr("Marked: %d"), {ids.size()});
    if (!ui.confirm(tr("Remove from the library"),
                    filled(tr("%s\n\nThe file stays on the disk. The card can be returned: Library, Removed books."), {what}))) {
        return;
    }
    // The rows of removed books are gone, so nothing may be drawn from them.
    base_.clear();
    view_.clear();
    card_.reset();
    browser_.load({});
    for_each_book(tr("Remove from the library"), ids, [&](const std::string& id) { library.remove(id); });
    marks_.clear();
}

void App::cmd_removed() {
    const std::string title = tr("Removed books");
    std::vector<std::pair<std::string, std::string>> found;     // the name and the id
    for (const std::string& id : library.cards().removed_ids()) {
        const auto card = library.cards().get_removed(id);
        if (!card) continue;
        bool back = false;                  // the same book has been added again
        for (const Json& f : card->data["files"]) back = back || !library.find_sha(f["sha256"]).empty();
        if (!back) found.emplace_back(printable(name_of(sort_name(card->data), card_text(card->data, "title"))), id);
    }
    if (found.empty()) {
        ui.message(title, tr("There are no removed books."));
        return;
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return std::pair(fold(a.first), a) < std::pair(fold(b.first), b); });
    std::vector<Ui::Item> items;
    for (const auto& f : found) items.push_back({f.first});
    const auto i = ui.choose(title, items, 0, tr("Enter - return to the library"), true);
    if (!i) return;
    if (library.restore(found[*i].second)) {
        set_query("");
        reload(found[*i].second);
    } else {
        say(tr("This book is already in the library"));
    }
}

// ---------------------------------------------------------------- texts that were not saved
void App::cmd_drafts() {
    const std::string title = tr("Unsaved texts");
    std::vector<SavedDraft> found;
    std::vector<Ui::Item> items;
    const auto ids_of = [](const SavedDraft& d) {
        std::vector<std::string> out;
        if (const auto book = d.place.find("book"); book != d.place.end() && book->is_string()) return std::vector<std::string>{*book};
        const auto ids = d.place.find("books");
        if (ids != d.place.end() && ids->is_array()) {
            for (const Json& id : *ids) {
                if (id.is_string()) out.push_back(id);
            }
        }
        return out;
    };
    const auto is_here = [&](const std::string& id) { return library.rows().contains(id); };
    for (const SavedDraft& d : saved_drafts(library.cards().drafts_dir())) {
        const auto ids = ids_of(d);
        const std::string field = d.place.value("field", "");
        std::string about = !field.empty() ? field_title(field) : d.place.contains("note") ? tr("Comment") : "";
        if (ids.size() == 1 && is_here(ids[0])) about = library.rows().at(ids[0]).title + ", " + about;
        items.push_back({d.time.substr(0, 10) + "  " + about + ": " + clipped(one_line(d.text), 60)});
        found.push_back(d);
    }
    if (found.empty()) {
        ui.message(title, tr("There are no texts that were not saved."));
        return;
    }
    const auto i = ui.choose(title, items, 0, tr("Enter - go on with the text, Esc - later"));
    if (!i) return;
    const SavedDraft& d = found[*i];
    const auto ids = ids_of(d);
    static const std::set<std::string> editable = {"title", "authors", "series", "number", "year",
                                                   "lang", "publisher", "isbn", "genres", "tags", "note", "annotation"};
    const std::string field = d.place.value("field", "");
    if (!ids.empty() && std::all_of(ids.begin(), ids.end(), is_here) && editable.contains(field)) {
        CardWindow(*this, ids).edit(field);
        return;
    }
    if (ids.size() == 1 && is_here(ids[0]) && d.place.contains("note")) {
        const Json& note = d.place["note"];
        const auto card = library.get(ids[0]);
        const Json* known = card && note.is_string() ? find_note(*card, note) : nullptr;
        if (known || is_note(note)) {
            const Json now = known ? *known : note;
            edit_note(ids[0], now, is_bookmark(now) ? tr("Bookmark") : tr("Comment"));
            return reload(ids[0]);
        }
    }
    // Its book or its note is no longer in the library.
    const int what = ui.ask(title, clipped(d.text, 1000), {to_translate("&Copy"), to_translate("&Delete it"), to_translate("&Later")});
    if (what == 0) say(ui.copy(d.text) ? tr("Copied") : tr("The clipboard cannot be used"));
    if (what == 1) disk_.remove(d.file);
}

// ---------------------------------------------------------------- the list
void App::set_sort(const std::string& key, bool reverse) {
    settings.sort = key;
    settings.sort_reverse = reverse;
    save_settings();
    reload();
}

void App::cmd_sort() {
    std::vector<Ui::Item> items;
    std::size_t now = 0;
    for (const Sort& s : sorts) {
        if (s.key == settings.sort) now = items.size();
        items.push_back({tr(s.title)});
    }
    if (const auto i = ui.choose(tr("Sort by"), items, now)) set_sort(sorts[*i].key, false);
}

void App::cmd_mark() {
    if (!selected()) return;
    const std::string id = selected()->id;
    if (!marks_.erase(id)) marks_.insert(id);
    at_ = std::min(at_ + 1, static_cast<int>(view_.size()) - 1);
}

void App::cmd_mark_all() {
    for (const Row* r : view_) marks_.insert(r->id);
}

// ---------------------------------------------------------------- the look, help
void App::cmd_theme() {
    std::vector<Ui::Item> items;
    std::size_t now = 0;
    for (const auto& [name, title] : theme_names()) {
        if (name == ui.palette.name()) now = items.size();
        items.push_back({tr(title)});
    }
    const auto i = ui.choose(tr("Color theme"), items, now);
    if (!i) return;
    settings.theme = theme_names()[*i].first;
    ui.palette.apply(settings.theme, settings.bold, colors_);
    save_settings();
}

void App::toggle_panel(bool Settings::*panel, int width) {
    settings.*panel = !(settings.*panel);
    focus_ = Focus::list;
    save_settings();
    if (settings.*panel && ui.width() < width) say(filled(tr("The panel is shown when the window has at least %d columns"), {width}));
}

void App::cmd_mouse() {
    settings.mouse = !settings.mouse;
    ui.use_mouse(settings.mouse);
    save_settings();
}

void App::cmd_language() {
    std::vector<Ui::Item> items;
    std::size_t now = 0;
    for (const auto& [code, name] : languages()) {
        if (code == interface_language()) now = items.size();
        items.push_back({name});
    }
    const auto i = ui.choose("Language / Язык / Langue", items, now);
    if (!i) return;
    settings.language = languages()[*i].first;
    set_language(settings.language);
    browser_.load(base_);
    save_settings();
}

void App::show_help() { ui.view_text(tr("Keys and commands"), help_text()); }

void App::cmd_about() {
    std::string text = std::string("dorli-cpp ") + DORLI_VERSION + "\n\n" + filled(tr("Books: %d"), {library.rows().size()}) + "\n\n" +
                       filled(tr("Library: %s"), {printable(utf8_of(library.cards().root()))}) + "\n" +
                       filled(tr("Settings: %s"), {printable(utf8_of(settings_file_))});
    if (!library.broken().empty()) {
        text += "\n\n" + tr("Card files that cannot be read (they are left as they are):");
        for (const std::string& name : library.broken()) text += "\n  " + name;
    }
    ui.view_text(tr("About"), text);
}

}  // namespace dorli
