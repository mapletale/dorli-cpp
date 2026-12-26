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

void App::cmd_backup() {
    const std::string title = tr("Back up the cards");
    if (library.rows().empty() && library.cards().removed_ids().empty()) return ui.message(title, tr("The library is empty."));
    const auto path = ask_path(title, "dorli-cards-" + utc_now().substr(0, 10) + ".zip");
    if (!path) return;
    {
        Query q = library.index().query("SELECT 1 FROM locations WHERE path = ?");
        q << utf8_of(*path);
        if (q.next()) return ui.message(title, tr("This is the file of the book itself."), true);
    }
    const auto result = back_up(library, *path, watch(title, tr("Stop? The unfinished file will be deleted.")));
    if (!result) return say(tr("The backup was not made"), true);
    ui.message(title, tr("The backup is ready and checked.") + "\n\n" + printable(utf8_of(*path)) + "\n\n" +
                          filled(tr("Books: %d"), {result->books}) + "\n\n" +
                          tr("It has the cards with notes, tags and places in the books. Copy the files of the books yourself."));
    show_unread(result->unread);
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
        text += "\n\n" + tr("The files of the books in this archive stay in it. Unpack them yourself and scan the folder.");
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

    if (replace) {
        if (!ui.confirm(title, tr("Replace the library? The books that are not in the other one will leave the list."), false)) return;
        // The rows go away, so nothing may be drawn from them.
        base_.clear();
        view_.clear();
        card_.reset();
        browser_.load({});
        const auto saved = restore_cards(library, other, watch(title, tr("Stop? The library stays as it is.")));
        reload();
        if (!saved) return say(tr("The library is as it was"));
        ui.message(title, filled(tr("Books: %d"), {library.rows().size()}) + "\n\n" + tr("The library as it was is saved here:") + "\n" +
                              printable(utf8_of(*saved)));
        show_unread(library.broken());
        return;
    }
    const ImportResult result = import_cards(library, other, watch(title, tr("Stop? What is already changed stays changed.")));
    set_query("");
    reload();
    text = result.whole ? "" : tr("Stopped. Do it again to take the rest.") + "\n\n";
    text += filled(tr("New books: %d"), {result.fresh});
    if (result.changed > 0) text += "\n" + filled(tr("Joined with the cards here: %d"), {result.changed});
    if (result.same > 0) text += "\n" + filled(tr("Nothing new in the cards: %d"), {result.same});
    if (result.removed > 0) text += "\n" + filled(tr("Stay among the removed books: %d"), {result.removed});
    if (result.folders > 0) text += "\n" + filled(tr("Folders to scan: %d"), {result.folders});
    if (result.virtual_libraries > 0) text += "\n" + filled(tr("Virtual libraries: %d"), {result.virtual_libraries});
    if (!result.saved.empty()) text += "\n\n" + tr("The library as it was is saved here:") + "\n" + printable(utf8_of(result.saved));
    ui.message(title, text);
    show_unread(result.unread);
}

}  // namespace dorli
