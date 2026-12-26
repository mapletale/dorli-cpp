// The windows of the book folder and of deleting files. The work itself is in bookfolder.cpp.
#include <algorithm>
#include <cstdio>

#include "app.h"
#include "archive.h"
#include "bookfolder.h"
#include "books.h"
#include "dlbook.h"
#include "sha256.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

// Does the file hold nothing but one book?
bool is_one_book(const Path& path) {
    if (is_dlbook(utf8_of(path))) return true;
    try {
        const auto items = Zip(Zip::OnDisk{path}).items();
        return std::count_if(items.begin(), items.end(), [](const Zip::Item& i) { return !i.member.ends_with('/'); }) == 1;
    } catch (const ZipError&) {
        return false;
    }
}

std::string in_lines(const std::vector<std::string>& paths, int room) {
    std::string out;
    for (const std::string& p : paths) out += (out.empty() ? "" : "\n") + clipped_left(printable(p), room);
    return out;
}

}  // namespace

std::string size_text(std::int64_t bytes) {
    const bool large = bytes >= std::int64_t{1} << 30;
    const double n = static_cast<double>(bytes) / static_cast<double>(std::int64_t{1} << (large ? 30 : 20));
    char out[32];
    std::snprintf(out, sizeof out, "%.1f ", std::max(0.1, n));
    return out + (large ? tr("GB") : tr("MB"));
}

// The one that is chosen, or the usual one.
std::string App::now_book_folder() const {
    if (!library.book_folder().empty()) return library.book_folder();
    return utf8_of(ui.top_folder.empty() ? default_book_folder() : ui.top_folder / "Dorli Library");
}

bool App::has_space(const std::string& title, const Path& folder, std::int64_t need) {
    Path there = folder;                    // it may not exist yet
    while (!file_exists(there) && there != there.parent_path()) there = there.parent_path();
    std::error_code e;
    const auto space = std::filesystem::space(there, e);
    if (e || space.available == static_cast<std::uintmax_t>(-1) || static_cast<std::uintmax_t>(need) < space.available) return true;
    ui.message(title,
               filled(tr("There is not enough free space: %s is needed, %s is free.\n%s"),
                      {size_text(need), size_text(static_cast<std::int64_t>(space.available)), printable(utf8_of(there))}),
               true);
    return false;
}

void App::show_failures(const Failures& failed) {
    if (failed.empty()) return;
    std::string text;
    for (const auto& [name, why] : failed) {
        text += (text.empty() ? "" : "\n") + std::string("## ") + clipped_left(printable(name), ui.width() - 10) + "\n   " + reason_text(why);
    }
    ui.view_text(filled(tr("Not done: %d"), {failed.size()}), text);
}

// ---------------------------------------------------------------- new books
void App::keep_books(const std::vector<std::string>& ids) {
    if (library.copy_books() == false) return;
    const auto outside = without_copy(library, ids);
    if (outside.empty()) return;
    if ((!library.copy_books() || library.book_folder().empty()) && !ask_to_keep(outside)) return;
    if (const auto copied = copy_now(outside); !copied.empty()) offer_to_delete(copied);
}

bool App::ask_to_keep(const std::vector<std::string>& ids) {
    const std::string title = tr("Book folder");
    std::string folder = now_book_folder();
    while (true) {
        const int what = ui.ask(title,
                                filled(tr("The library can keep its own copies of books in one folder. Then they do not depend on where the "
                                          "files came from.\n\nFolder: %s\nNew books: %d, %s\n\nCopy them there, and the books you add later?"),
                                       {printable(folder), ids.size(), size_text(library.total_size(ids))}),
                                {to_translate("&Copy"), to_translate("Another &folder..."), to_translate("Do &not copy")});
        if (what == 1) {
            folder = ask_book_folder(folder).value_or(folder);
            continue;
        }
        if (what == 0) {
            library.set_book_folder(folder);
            library.set_copy_books(true);
            return true;
        }
        if (what == 2) {
            library.set_copy_books(false);
            say(tr("Books stay where they are. Library, Book folder changes this"));
        }
        return false;
    }
}

// A folder for the books; it is made if it is not there.
std::optional<std::string> App::ask_book_folder(const std::string& now) {
    const std::string title = tr("Book folder");
    std::string value = now;
    while (true) {
        const auto typed = ui.prompt(title, tr("Folder (a new one will be made):"), value, 76);
        const std::string text = typed ? to_utf8(strip(from_utf8(*typed))) : "";
        if (text.empty()) return std::nullopt;
        const Path home = ui.top_folder.empty() ? home_dir() : ui.top_folder;
        const Path folder = text.starts_with("~/") || text.starts_with("~\\") ? home / path_of(text.substr(2)) : full_path(path_of(text));
        value = utf8_of(folder);
        const Path dornix = dornix_books(), probe = folder / ".dorli-test";
        std::string why;
        std::error_code e;
        if (!ui.top_folder.empty() && !value.starts_with(utf8_of(ui.top_folder))) {
            why = tr("The folder cannot be written to.");
        } else if (in_calibre(folder / "x")) {
            why = tr("This is a calibre library. Choose a folder of its own for the books.");
        } else if (!dornix.empty() && std::filesystem::equivalent(folder, dornix, e)) {
            why = tr("Dornix Library keeps its books in this folder. Choose another one.");
        } else {
            try {
                disk_.make_dirs(folder);
                disk_.write(probe, "", false);
                disk_.remove(probe);
                return value;
            } catch (const DiskError&) {
                why = tr("The folder cannot be written to.");
            }
        }
        ui.message(title, why, true);
    }
}

// Returns the books that were copied.
std::vector<std::string> App::copy_now(const std::vector<std::string>& ids) {
    const std::string title = tr("Copying books"), folder = library.book_folder();
    if (library.is_disconnected() &&
        ui.ask(title,
               filled(tr("The library has books in this folder, but now it is empty or not there:\n%s\n\nIs its disk connected? "
                         "Library, Book folder can copy the new books later."),
                      {printable(folder)}),
               {to_translate("Do &not copy"), to_translate("&Copy anyway")}) != 1) {
        return {};
    }
    if (!has_space(title, path_of(folder), library.total_size(ids))) return {};
    CopyResult result;
    try {
        result = copy_books(library, ids, steps(title, tr("Stop copying? The books already copied stay in the book folder.")));
    } catch (const std::exception&) {
        reload();
        throw;
    }
    reload();
    show_failures(result.failed);
    say(filled(tr("Copied into the book folder: %d"), {result.copied.size()}));
    return result.copied;
}

// ---------------------------------------------------------------- the originals
// The copies are made and checked: are the originals still needed?
void App::offer_to_delete(const std::vector<std::string>& ids) {
    if (library.keep_originals()) return;
    const std::string title = tr("Original files");
    Originals found(library, ids);
    if (found.paths.empty()) {
        for (const auto& reason : found.kept) {
            if (reason.first != kept_dlbook) return say(filled(tr("Copied: %d. The originals stay: %s"), {ids.size(), tr(reason.first)}));
        }
        return;
    }
    const int room = ui.width() - 10;
    std::string text = filled(tr("The books are copied and the copies are checked: %d.\nNow the library does not need the original files: %d, %s."),
                              {ids.size(), found.paths.size(), size_text(found.size)});
    if (found.paths.size() <= 3) text += "\n\n" + in_lines(found.paths, std::min(60, room));
    for (const auto& [why, paths] : found.kept) text += "\n\n" + filled(tr("Other files stay, %d: %s."), {paths.size(), tr(why)});
    text += "\n\n" + tr("Delete the originals for good?");
    int what;
    do {
        what = ui.ask(title, text, {to_translate("&Keep"), to_translate("&Delete"), to_translate("&List"), to_translate("&Never ask")});
        if (what == 2) ui.view_text(title, in_lines(found.paths, room));
    } while (what == 2);
    if (what == 3) {
        library.set_keep_originals(true);
        say(tr("The originals stay. Library, Book folder changes this"));
    } else if (what == 1) {
        delete_originals(title, found);
        say(filled(tr("Originals deleted: %d"), {found.deleted}));
    }
}

void App::delete_originals(const std::string& title, Originals& originals) {
    try {
        originals.remove(steps(title, tr("Stop deleting?")));
    } catch (const std::exception&) {
        reload();
        throw;
    }
    reload();
    show_failures(originals.failed);
}

// ---------------------------------------------------------------- Library, Book folder
void App::cmd_book_folder() {
    const std::string title = tr("Book folder");
    std::size_t at = 0;
    while (true) {
        const std::string folder = now_book_folder();
        const bool on = library.copy_books() == true && !library.book_folder().empty();
        const auto outside = without_copy(library);
        const auto i = ui.choose(title + ": " + clipped_left(printable(folder), 50),
                                 {{filled(tr("Copy the books that are not there yet (%d)"), {outside.size()})},
                                  {filled(tr("Copy new books: %s"), {on ? tr("on") : tr("off")})},
                                  {filled(tr("Ask about deleting the originals: %s"), {library.keep_originals() ? tr("off") : tr("on")})},
                                  {tr("Another folder..."), true}},
                                 at, tr("Enter - change, Esc - back"));
        if (!i) return;
        at = *i;
        if (at == 0 && outside.empty()) {
            say(tr("All the books that have files are in the book folder"));
        } else if (at == 0) {
            if (!ui.confirm(title, filled(tr("Copy into the folder %s?\nBooks: %d, %s"),
                                          {printable(folder), outside.size(), size_text(library.total_size(outside))}))) {
                continue;
            }
            library.set_book_folder(folder);
            if (const auto copied = copy_now(outside); !copied.empty()) offer_to_delete(copied);
        } else if (at == 1) {
            library.set_book_folder(folder);
            library.set_copy_books(!on);
        } else if (at == 2) {
            library.set_keep_originals(!library.keep_originals());
        } else {
            move_book_folder();
        }
    }
}

// Another folder; the books come along if the user wants.
void App::move_book_folder() {
    const std::string title = tr("Book folder"), old = library.book_folder();
    const auto folder = ask_book_folder(now_book_folder());
    if (!folder || *folder == old) return;
    std::vector<std::string> own;
    if (!old.empty()) {
        const auto outside = without_copy(library);         // sorted
        for (const auto& row : library.rows()) {
            if (!std::binary_search(outside.begin(), outside.end(), row.first)) own.push_back(row.first);
        }
    }
    library.set_book_folder(*folder);
    const auto ids = without_copy(library, own);
    if (ids.empty()) return;
    const int what = ui.ask(title,
                            filled(tr("Move the books from the old folder?\n%s\nBooks: %d, %s"),
                                   {printable(old), ids.size(), size_text(library.total_size(ids))}),
                            {to_translate("&Move"), to_translate("&Leave them there"), to_translate("&Cancel")});
    if (what == 0) {
        if (const auto copied = copy_now(ids); !copied.empty()) {
            Originals originals(library, copied, path_of(old));
            delete_originals(title, originals);
        }
    } else if (what != 1) {
        library.set_book_folder(old);
    }
}

// ---------------------------------------------------------------- Book, Delete the file
// Every file of one book, the library's own copy too.
void App::cmd_delete_file() {
    if (!selected()) return;
    const std::string id = selected()->id, name = selected()->title, title = tr("Delete the file from the disk");
    const auto card = library.get(id);
    if (!card) throw LibraryError("the card cannot be read");
    std::vector<std::string> paths, shared;
    for (const Json& f : (*card)["files"]) {
        for (const Json& x : f["locations"]) {
            const Location place = location_of(x);
            if (!file_exists(path_of(place.path))) continue;
            auto& list = !place.member.empty() && !is_one_book(path_of(place.path)) ? shared : paths;
            if (std::find(list.begin(), list.end(), place.path) == list.end()) list.push_back(place.path);
            if (&list == &shared) continue;
            bool same = false;
            try {
                same = f["sha256"] == sha256(read_book(path_of(place.path), place.member).data);
            } catch (const std::exception&) {
            }
            if (!same) {
                return ui.message(title, filled(tr("The file has changed and may hold another book now. Scan the folder first:\n%s"),
                                                {printable(place.path)}), true);
            }
        }
    }
    if (paths.empty() && !shared.empty()) {
        return ui.message(title, filled(tr("The book is inside an archive with other files:\n%s"), {printable(shared.front())}), true);
    }
    if (paths.empty()) return ui.message(title, tr("The file is already missing."));
    if (!ui.confirm(title, filled(tr("%s\n\n%s\n\nThe file will be deleted for good. Delete it?"), {name, in_lines(paths, ui.width() - 10)}), false)) {
        return;
    }
    base_.clear();                          // nothing may be drawn from the row of the book
    view_.clear();
    card_.reset();
    browser_.load({});
    try {
        for (const std::string& path : paths) {
            if (library.is_own(path)) {
                discard_copy(disk_, path_of(path));
            } else {
                disk_.remove(path_of(path));
            }
        }
        if (shared.empty()) library.remove(id);
    } catch (const std::exception&) {
        reload();
        throw;
    }
    reload();
    say(tr("The file is deleted"));
}

}  // namespace dorli
