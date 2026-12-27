// The windows of the backup and of bringing cards in. The work itself is in backup.cpp.
#include <chrono>

#include "app.h"
#include "backup.h"
#include "text.h"
#include "times.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

// A bar while the work goes on; Esc asks whether to stop it.
std::function<bool(const std::string&, std::size_t, std::size_t)> App::steps(const std::string& title, const std::string& question) {
    using Clock = std::chrono::steady_clock;
    return [this, title, question, drawn = Clock::now()](const std::string& what, std::size_t done, std::size_t total) mutable {
        if (Clock::now() - drawn < std::chrono::milliseconds(100)) return true;
        ui.progress(title, printable(what), done, total);
        drawn = Clock::now();
        const auto e = ui.poll();
        return !e || !e->is("Esc") || !ui.confirm(title, question, false);
    };
}

std::function<bool(std::size_t, std::size_t)> App::watch(const std::string& title, const std::string& question) {
    return [step = steps(title, question)](std::size_t done, std::size_t total) mutable { return step("", done, total); };
}

void App::show_unread(const std::vector<std::string>& names) {
    if (names.empty()) return;
    std::string text;
    for (const std::string& name : names) text += printable(name) + "\n";
    ui.view_text(filled(tr("Cards that cannot be read: %d"), {names.size()}), text);
}

void App::show_without_file(const std::vector<std::string>& titles) {
    if (titles.empty()) return;
    std::string text;
    for (const std::string& t : titles) text += printable(t) + "\n";
    ui.view_text(filled(tr("Books without a file: %d"), {titles.size()}), text);
}

void App::show_dictionaries_left(const std::vector<std::string>& names) {
    if (names.empty()) return;
    std::string text;
    for (const std::string& name : names) text += printable(name) + "\n";
    ui.view_text(filled(tr("Dictionaries that were not copied: %d"), {names.size()}), text);
}

void App::cmd_backup() {
    const std::string title = tr("Back up the library");
    if (library.rows().empty() && library.cards().removed_ids().empty()) return ui.message(title, tr("The library is empty."));
    const std::int64_t size = library.total_size(library.cards().ids());
    const int what = ui.ask(title,
                            filled(tr("One ZIP file with all the cards: tags, notes, highlights, places in books, virtual libraries; and the "
                                      "books themselves with the dictionaries, if you want.\n\nBooks: %d, %s"),
                                   {library.rows().size(), size_text(size)}),
                            {to_translate("&With the books"), to_translate("Without the &books"), to_translate("&Cancel")});
    if (what != 0 && what != 1) return;
    const bool with_books = what == 0;
    const auto path = ask_path(title, (with_books ? "dorli-library-" : "dorli-cards-") + utc_now().substr(0, 10) + ".zip");
    if (!path) return;
    {
        Query q = library.index().query("SELECT 1 FROM locations WHERE path = ?");
        q << utf8_of(*path);
        if (q.next()) return ui.message(title, tr("This is the file of the book itself."), true);
    }
    if (with_books && !has_space(title, path->parent_path(), size)) return;
    const auto result = back_up(library, *path, watch(title, tr("Stop? The unfinished file will be deleted.")), with_books);
    if (!result) return say(tr("The backup was not made"), true);
    std::string text = tr("The backup is ready and checked.") + "\n\n" + printable(utf8_of(*path)) + "\n\n" +
                       filled(tr("Books: %d"), {result->books}) + "\n" + filled(tr("Size: %s"), {size_text(result->size)});
    if (!with_books) text += "\n\n" + tr("It has the cards with notes, tags and places in the books. Copy the files of the books yourself.");
    ui.message(title, text);
    show_without_file(result->missing);
    show_unread(result->unread);
    show_dictionaries_left(result->dictionaries_left_out);
}

void App::cmd_import() {
    const std::string title = tr("Bring cards in");
    const auto dornix = dornix_library();
    std::vector<Ui::Item> items;
    if (dornix) items.push_back({filled(tr("Dornix Library on this computer: %s"), {printable(utf8_of(*dornix))})});
    items.push_back({tr("A backup: a ZIP file...")});
    items.push_back({tr("A folder with another library...")});
    const auto i = ui.choose(title, items);
    if (!i) return;
    Path path;
    if (dornix && *i == 0) {
        path = *dornix;
    } else {
        const bool folder = *i + 1 == items.size();
        const auto chosen = ui.choose_file(title, last_folder_, folder, [](const std::string& name) { return fold(name).ends_with(".zip"); });
        if (!chosen) return;
        last_folder_ = folder ? *chosen : chosen->parent_path();
        path = *chosen;
    }

    OtherLibrary other(path, library);
    std::string text = printable(utf8_of(path)) + "\n";
    if (!other.created().empty()) text += filled(tr("Made: %s"), {printable(other.created())}) + "\n";
    text += filled(tr("Books: %d"), {other.books()}) + "\n\n" + tr("Nothing is changed there.");
    if (other.with_files()) {
        text += "\n\n" + filled(tr("The archive has the books too, %s. Those that are not on this computer will go to the book folder:\n%s"),
                                {size_text(other.files_size()), printable(now_book_folder())});
    }
    bool replace = false;
    if (library.rows().empty() && library.cards().removed_ids().empty()) {
        if (!ui.confirm(title, text + "\n\n" + tr("Add these cards to the library?"))) return;
    } else {
        const int what = ui.ask(title,
                                text + "\n\n" +
                                    filled(tr("Add these cards to the library, or replace the library with them? When they are added, what "
                                              "you have written here stays, and the notes of both sides are kept. The library as it is now "
                                              "(books: %d) is saved to a backup first."),
                                           {library.rows().size()}),
                                {to_translate("&Add"), to_translate("&Replace"), to_translate("&Cancel")});
        if (what != 0 && what != 1) return;
        replace = what == 1;
    }

    const Path books = other.with_files() ? path_of(now_book_folder()) : Path();
    if (replace) {
        if (!ui.confirm(title, tr("Replace the library? The books that are not in the other one will leave the list."), false)) return;
        if (!books.empty() && !has_space(title, books, other.files_size())) return;
        // The rows go away, so nothing may be drawn from them.
        base_.clear();
        view_.clear();
        card_.reset();
        browser_.load({});
        const auto done = restore_cards(library, other, watch(title, tr("Stop? The library stays as it is.")), books);
        reload();
        if (!done) return say(tr("The library is as it was"));
        text = filled(tr("Books: %d"), {library.rows().size()});
        if (done->files > 0) text += "\n" + filled(tr("Taken out of the archive: %d"), {done->files});
        if (done->dictionaries.fresh > 0) text += "\n" + filled(tr("New dictionaries: %d"), {done->dictionaries.fresh});
        if (!done->saved.empty()) text += "\n\n" + tr("The library as it was is saved here:") + "\n" + printable(utf8_of(done->saved));
        ui.message(title, text);
        show_without_file(done->missing);
        show_unread(library.broken());
        show_dictionaries_left(done->dictionaries.failed);
        return;
    }
    if (!books.empty() && !has_space(title, books, other.files_size())) return;
    const ImportResult result = import_cards(library, other, watch(title, tr("Stop? What is already changed stays changed.")), books);
    set_query("");
    reload();
    text = result.whole ? "" : tr("Stopped. Do it again to take the rest.") + "\n\n";
    text += filled(tr("New books: %d"), {result.fresh});
    if (result.changed > 0) text += "\n" + filled(tr("Joined with the cards here: %d"), {result.changed});
    if (result.same > 0) text += "\n" + filled(tr("Nothing new in the cards: %d"), {result.same});
    if (result.removed > 0) text += "\n" + filled(tr("Stay among the removed books: %d"), {result.removed});
    if (result.files > 0) text += "\n" + filled(tr("Taken out of the archive: %d"), {result.files});
    if (result.dictionaries.fresh > 0) text += "\n" + filled(tr("New dictionaries: %d"), {result.dictionaries.fresh});
    if (result.folders > 0) text += "\n" + filled(tr("Folders to scan: %d"), {result.folders});
    if (result.virtual_libraries > 0) text += "\n" + filled(tr("Virtual libraries: %d"), {result.virtual_libraries});
    if (!result.saved.empty()) text += "\n\n" + tr("The library as it was is saved here:") + "\n" + printable(utf8_of(result.saved));
    ui.message(title, text);
    show_without_file(result.missing);
    show_unread(result.unread);
    show_dictionaries_left(result.dictionaries.failed);
}

}  // namespace dorli
