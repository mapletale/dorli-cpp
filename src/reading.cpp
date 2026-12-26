// Opening books, and the notes of books: the part of the main window that has to do with reading.
#include <algorithm>
#include <chrono>

#include "app.h"
#include "books.h"
#include "card_window.h"
#include "dlbook.h"
#include "notes_list.h"
#include "reader.h"
#include "sha256.h"
#include "text.h"
#include "times.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::size_t recent_books = 30;

std::string authors_of(const Json& card) {
    std::string out;
    for (const std::string& a : card_list(card, "authors")) out += (out.empty() ? "" : ", ") + a;
    return out;
}

}  // namespace

// ---------------------------------------------------------------- reading
void App::read(const std::string& id, const std::optional<Json>& note) {
    const std::string title = tr("Reading mode");
    const auto card = library.get(id);
    if (!card) return ui.message(title, tr("The card cannot be read."), true);
    std::optional<Book> book;
    std::string problems;
    bool here = false;
    for (const Json& f : (*card)["files"]) {
        if (f.value("drm", false)) {
            return ui.message(title, tr("This book is protected (DRM). The library can keep its card, but cannot open it."), true);
        }
    }
    for (const Json& f : (*card)["files"]) {
        const auto places = f.find("locations");
        for (const Json& l : places != f.end() && places->is_array() ? *places : Json::array()) {
            const Location place = location_of(l);
            const Path path = path_of(place.path);
            if (book || !file_exists(path)) continue;
            here = true;
            if (is_external(f.value("type", ""))) return read_outside(id, f, place);
            draw();
            ui.put(0, status_y_, " " + tr("Opening the book...") + " ", Role::status_filter, ui.width());
            ui.show();
            try {
                const BookFile file = read_book(path, place.member);
                if (sha256(file.data) != f.value("sha256", "")) {
                    throw BookError(to_translate("the file has changed; scan the folder or show where the file is"));
                }
                book = load_book(file.name, file.data);
            } catch (const std::exception& e) {         // the next copy of the book may be good
                problems += "\n" + printable(place.path) + "\n" + reason_text(e.what());
            }
        }
    }
    if (!book) {
        if (here) return ui.message(title, tr("Cannot open the book:") + problems, true);
        if (ui.confirm(title, tr("The file of this book is missing. Show where it is now?"))) {
            reload(id);
            execute("locate");
        }
        return;
    }
    book->title = card_text(*card, "title");
    book->author = authors_of(*card);
    mark_opened(id);
    forget_said();
    Reader reader(*this, id, *book, card->contains("position") ? (*card)["position"] : Json(), note);
    if (reader.lost()) say(tr("The old place was not found in the text; starting from the beginning"));
    if (book->damaged) {
        ui.message(book->title, filled(tr("The file is damaged. Parts that cannot be read are left out: %d"), {book->damaged}), true);
    }
    reader.run();
    reload(id);
    if (!note && reader.at_the_end() && (*card)["status"] != "finished" &&
        ui.confirm(book->title, tr("The last page. Mark the book as finished?"))) {
        change_cards({id}, [](Json& c) {
            c["status"] = "finished";
            return true;
        });
    }
}

// PDF and other books that only another program can show.
void App::read_outside(const std::string& id, const Json& file, const Location& place) {
    const std::string type = file["type"], name = to_utf8(upper(from_utf8(type)));
    Path path = path_of(place.path);
    try {
        if (!place.member.empty()) {        // a copy of the book out of the archive
            path = library.cards().root() / "opened" / path_of(file.value("sha256", "") + "." + type);
            if (!file_exists(path)) write_atomic(disk_, path, read_book(path_of(place.path), place.member).data, false);
        }
    } catch (const std::exception& e) {
        return ui.message(name, tr("Cannot open the book:") + "\n" + printable(place.path) + "\n" + reason_text(e.what()), true);
    }
    if (!ui.desktop.open(path)) {
        return ui.message(name, filled(tr("Books of this type cannot be read here yet, and no other program was found to open them. The file:\n%s"),
                                       {printable(place.path)}));
    }
    mark_opened(id);
    reload(id);
    say(filled(tr("%s is opened in another program"), {name}));
}

void App::mark_opened(const std::string& id) {
    library.update(id, [](Json& c) {
        c["opened"] = utc_now();
        if (c["status"] == "new" || c["status"] == "paused") c["status"] = "reading";
        return true;
    });
}

void App::cmd_read() {
    if (selected()) read(std::string(selected()->id));
}

void App::cmd_recent() {
    std::vector<const Row*> rows = library.find("", Order::opened);
    std::erase_if(rows, [](const Row* r) { return r->opened.empty(); });
    if (rows.size() > recent_books) rows.resize(recent_books);
    const std::string title = tr("Continue reading");
    if (rows.empty()) return ui.message(title, tr("You have not opened any books yet."));
    const int room = std::clamp(ui.width() - 16, 10, 80);
    std::vector<Ui::Item> items;
    std::vector<std::string> ids;
    for (const Row* r : rows) {
        const std::string name = shortened(printable((r->sort.empty() ? "" : r->sort + " - ") + r->title), room);
        const std::string percent = std::to_string(static_cast<int>(r->percent)) + "%";
        items.push_back({name + repeated(" ", room - text_width(name) + 5 - static_cast<int>(percent.size())) + percent});
        ids.push_back(r->id);
    }
    if (const auto i = ui.choose(title, items, 0, tr("Enter - read, Esc - back"), true)) read(ids[*i]);
}

// ---------------------------------------------------------------- notes
void App::cmd_notes() {
    if (selected()) show_notes(std::string(selected()->id));
}

void App::cmd_all_notes() { show_notes(""); }

void App::show_notes(const std::string& id) {
    const auto chosen = NotesList(*this, id).run();
    reload();
    if (chosen) read(chosen->first, std::optional<Json>(std::in_place, chosen->second));
}

void App::edit_field(const std::string& id, const std::string& field) { CardWindow(*this, {id}).edit(field); }

bool App::edit_note(const std::string& id, const Json& note, const std::string& title) {
    const std::string note_id = note["id"];
    const auto in_card = [&](const Json& card) {
        const Json* now = find_note(card, note_id);
        return now ? *now : note;
    };
    const auto card = library.get(id);
    if (!card) throw LibraryError("the card cannot be read");
    const bool known = find_note(*card, note_id);
    const Json now = in_card(*card);
    const bool mark = is_bookmark(note);
    const char* key = mark ? "name" : "comment";
    // A draft of a new note holds the whole note, so it can be saved without opening the book.
    const Json place = {{"book", id}, {"note", known ? Json(note_id) : note}};
    bool saved = false;
    const auto save = [&](const std::string& typed) {
        const Text wide = from_utf8(typed);
        const std::string text = mark ? to_utf8(join(split_words(wide), U" ")) : to_utf8(strip(wide));
        library.update(id, [&](Json& c) {
            Json n = in_card(c);
            if (!mark && text.empty() && (!known || n.value("color", "").empty())) return drop_note(c, note_id);
            n[key] = text;
            n["changed"] = utc_now();
            put_note(c, n);
            return saved = true;
        });
    };
    const std::string text = now.value(key, "");
    if (mark) {
        ui.form(title, {{tr("Name (may be left empty):"), text}}, 60, [&](const auto& values) { save(values[0]); }, place);
    } else {
        ui.edit_text(title, text, place, save);
    }
    return saved;
}

std::optional<std::string> App::ask_color(const std::string& now) {
    std::vector<Ui::Item> items;
    for (const char* c : note_colors) items.push_back({std::to_string(items.size() + 1) + "  " + color_name(c)});
    const auto i = ui.choose(tr("Color"), items, static_cast<std::size_t>(std::max(0, color_index(now))));
    return i ? std::optional<std::string>(note_colors[*i]) : std::nullopt;
}

// ---------------------------------------------------------------- saving notes as Markdown
void App::cmd_export() { export_notes(targets()); }

void App::export_notes(const std::vector<std::string>& ids, const std::vector<BookNote>* chosen) {
    const std::string title = tr("Export the notes");
    const NoteLabels labels = {tr("Comment on the whole book"), tr("Bookmark"), tr("comment"), color_name};
    std::string out, name;
    std::set<std::string> files;
    int count = 0;
    for (const std::string& id : ids) {
        const auto card = library.get(id);
        if (!card) continue;
        for (const Location& l : locations_of(*card)) files.insert(l.path);
        std::vector<Json> found;
        if (chosen) {
            for (const auto& [book, note] : *chosen) {
                if (book == id) found.push_back(note);
            }
        } else {
            found = notes_of(*card);
            std::stable_sort(found.begin(), found.end(), [](const Json& a, const Json& b) { return first_place(a) < first_place(b); });
        }
        if (found.empty() && card_text(*card, "note").empty()) continue;
        out += (out.empty() ? "" : "\n") + notes_as_markdown(*card, found, labels);
        name = card_text(*card, "title");
        ++count;
    }
    if (!count) return ui.message(title, tr("There are no notes yet."));
    const auto path = ask_path(title, (count == 1 ? name : tr("Notes")) + ".md");
    if (!path) return;
    if (files.contains(utf8_of(*path))) return ui.message(title, tr("This is the file of the book itself."), true);
    write_atomic(disk_, *path, printable(out));
    say(filled(tr("Saved: %s"), {printable(utf8_of(*path))}));
}

// One file with the book, its card and notes, for another computer or another person.
void App::cmd_pack() {
    if (!selected()) return;
    const std::string title = tr("Pack with the notes");
    const auto card = library.get(selected()->id);
    if (!card) throw LibraryError("the card cannot be read");
    std::optional<BookFile> book;
    for (const Json& f : (*card)["files"]) {
        for (const Json& place : f["locations"]) {
            const Location l = location_of(place);
            try {
                book = read_book(path_of(l.path), l.member);
            } catch (const std::exception&) {       // the next copy
                continue;
            }
            if (f["sha256"] == sha256(book->data)) break;
            book.reset();
        }
        if (book) break;
    }
    if (!book) return ui.message(title, tr("The file of this book is missing or has changed."), true);
    const int personal = ui.ask(title,
                                tr("The file will hold the book, the card, the tags and all your notes and comments. Add your place in the "
                                   "book, the status and the rating too?"),
                                {to_translate("&Yes"), to_translate("&No")});
    if (personal < 0) return;
    const std::string author = sort_name(*card);
    const auto path = ask_path(title, (author.empty() ? "" : author + " - ") + card_text(*card, "title") + ".dlbook");
    if (!path) return;
    const auto places = locations_of(*card);
    if (std::any_of(places.begin(), places.end(), [&](const Location& l) { return l.path == utf8_of(*path); })) {
        return ui.message(title, tr("This is the file of the book itself."), true);
    }
    std::optional<Picture> cover;
    try {
        cover = read_cover(book->name, book->data);
    } catch (const std::exception&) {       // a damaged picture is not a reason to stop
    }
    write_atomic(disk_, *path, make_dlbook(*card, book->name, book->data, cover, personal == 0));
    say(filled(tr("Saved: %s"), {printable(utf8_of(*path))}));
}

// Where to save a file. An existing one is replaced only after a question.
std::optional<Path> App::ask_path(const std::string& title, const std::string& name) {
    Text safe = from_utf8(printable(name));
    for (char32_t& c : safe) {
        if (c < 0x20 || TextView(U"\\/:*?\"<>|").find(c) != TextView::npos) c = U'_';
    }
    if (safe.size() > 80) {
        const Text ending = safe.substr(std::min(safe.rfind(U'.'), safe.size()));
        safe = safe.substr(0, 80 - std::min<std::size_t>(ending.size(), 10)) + ending;
    }
    const Path file = path_of(to_utf8(strip(safe, U" .")));
    const Path home = ui.top_folder.empty() ? home_dir() : ui.top_folder;
    const Path folder = save_folder_.empty() ? home : save_folder_;         // a name without a folder is a file in this one
    Path path = folder / file;
    while (true) {
        const auto typed = ui.prompt(title, tr("Save to the file:"), utf8_of(path), 76);
        if (!typed) return std::nullopt;
        const std::string text = to_utf8(strip(from_utf8(*typed)));
        if (text.empty()) return std::nullopt;
        path = text.starts_with("~/") || text.starts_with("~\\") ? home / path_of(text.substr(2)) : full_path(folder / path_of(text));
        std::error_code e;
        if (std::filesystem::is_directory(path, e)) path /= file;
        const bool allowed = ui.top_folder.empty() || utf8_of(path).starts_with(utf8_of(ui.top_folder));
        if (!allowed || !std::filesystem::is_directory(path.parent_path(), e)) {
            ui.message(title, filled(tr("Not found: %s"), {printable(utf8_of(path.parent_path()))}), true);
        } else if (!std::filesystem::exists(path, e) ||
                   ui.confirm(title, filled(tr("The file already exists. Replace it?\n%s"), {printable(utf8_of(path))}), false)) {
            save_folder_ = path.parent_path();
            return path;
        }
    }
}

}  // namespace dorli
