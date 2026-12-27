// The main window: the list of books, the menus and the commands.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "library.h"
#include "net.h"
#include "panels.h"
#include "scan.h"
#include "settings.h"
#include "ui.h"

namespace dorli {

// Why a file cannot be read, in the language of the interface.
std::string reason_text(const std::string& text);
std::string size_text(std::int64_t bytes);      // "12.3 MB"

class Asker;
class Originals;

class App {
public:
    // colors: see terminal_colors().
    App(Console& console, Desktop& desktop, Disk& disk, Library& library, Path settings_file, int colors);

    // Folders to scan and files to add; then the windows, until the user leaves or the terminal is closed.
    void run(const std::vector<std::string>& paths = {});

    // ---------------------------------------------------------- for the panels and the card
    Ui ui;
    Library& library;
    Settings settings;
    std::unique_ptr<const Net> net = std::make_unique<Web>();
    const std::string& query() const { return query_; }
    void set_query(const std::string& query);
    // Shows only the books that match; the same filter once more shows all of them again. add: one more condition, or
    // the end of it.
    void apply_filter(const std::string& query, bool add = false);
    void open_virtual(const std::string& name);
    const Row* selected() const { return view_.empty() ? nullptr : view_[static_cast<std::size_t>(at_)]; }
    const Json* selected_card();
    // Changes the cards of one book or of many and shows the list again. change() returns false if there is nothing
    // to save.
    void change_cards(const std::vector<std::string>& ids, const std::function<bool(Json&)>& change);
    // Calls step() for every book; a window with a bar appears if there are many. False if the user has stopped it.
    bool for_each_book(const std::string& title, const std::vector<std::string>& ids,
                       const std::function<void(const std::string&)>& step);
    std::optional<std::string> ask_status(const std::string& now);
    std::optional<int> ask_rating(int now);
    // Looks for facts about the books on the internet.
    void find_online(const std::vector<std::string>& ids);
    // The opinion of an AI through the clipboard, see ai.h. ids: the chosen books. Both return the changed ones.
    std::vector<std::string> ask_ai(const std::vector<std::string>& ids);
    std::vector<std::string> take_ai_answer(const std::vector<std::string>& ids, const std::optional<std::string>& text = std::nullopt);
    // A file that the user chooses, in the folder of the last one.
    std::optional<Path> ask_file(const std::string& title, const std::function<bool(const std::string&)>& accept);
    Disk& disk() { return disk_; }
    void show_cover(const std::string& id);
    void open_card();
    void show_help();
    void draw();
    // One line at the bottom of the window, until the next key.
    void say(const std::string& text, bool error = false);
    const std::string& said() const { return message_; }
    void forget_said() { message_.clear(); }
    void save_settings();
    // Nothing that goes wrong in the action closes the program: the user is told.
    void guarded(const std::function<void()>& action);

    // ---------------------------------------------------------- reading and notes, see reading.cpp
    // Opens the book where the reading stopped, or at one of its notes.
    void read(const std::string& id, const std::optional<Json>& note = std::nullopt);
    void read_outside(const std::string& id, const Json& file, const Location& place);
    void mark_opened(const std::string& id);
    // The name of a bookmark or the comment of a highlight. note: from the card, or a new one that is saved with its
    // text. Returns false if the user has left it as it was.
    bool edit_note(const std::string& id, const Json& note, const std::string& title);
    void edit_field(const std::string& id, const std::string& field);
    std::optional<std::string> ask_color(const std::string& now);
    // Notes of several books as Markdown. chosen: only these notes, in this order.
    using BookNote = std::pair<std::string, Json>;
    void export_notes(const std::vector<std::string>& ids, const std::vector<BookNote>* chosen = nullptr);

private:
    friend class Asker;
    enum class Focus { list, browser, details };
    struct MenuItem {
        const char* label;          // English; nullptr is a line between the parts
        const char* command;
    };
    struct Menu {
        const char* title;
        std::vector<MenuItem> items;
    };
    struct Column {
        std::string key, title;
        int x, w;
    };
    using Books = std::vector<const Row*>;

    // app.cpp: the window itself
    void open_paths(const std::vector<std::string>& paths);
    void handle(const Event& e);
    void on_mouse(const Event& e);
    void reload(std::string select = "");
    void filter(const std::string& select);
    std::vector<std::string> targets() const;       // the marked books, or the selected one
    std::pair<int, int> panels(int w) const;
    void draw_menu_bar(int w);
    void draw_list(int x0, int w);
    void draw_status(int w);
    void draw_keys(int w);
    std::vector<Column> columns(int x0, int w) const;
    std::string cell(const Row& r, const std::string& key) const;
    void run_menu(std::size_t menu);
    std::optional<std::size_t> menu_for(const std::string& key) const;
    bool is_on(const std::string& command) const;
    void execute(const std::string& command);
    static const std::vector<Menu>& menus();
    static std::string key_of(const std::string& command);

    std::vector<std::string> ai_done(const std::vector<std::string>& changed);
    void show_notes(const std::string& id);
    std::optional<Path> ask_path(const std::string& title, const std::string& name);

    // keeping.cpp
    std::function<bool(std::size_t, std::size_t)> watch(const std::string& title, const std::string& question);
    // The same with the name of what is being done.
    std::function<bool(const std::string&, std::size_t, std::size_t)> steps(const std::string& title, const std::string& question);
    void show_without_file(const std::vector<std::string>& titles);
    void show_dictionaries_left(const std::vector<std::string>& names);
    void show_unread(const std::vector<std::string>& names);
    void cmd_backup();
    void cmd_import();

    // keeping_books.cpp: the book folder
    // New books: copies them into the book folder and offers to delete the originals.
    void keep_books(const std::vector<std::string>& ids);
    std::string now_book_folder() const;
    bool ask_to_keep(const std::vector<std::string>& ids);
    std::optional<std::string> ask_book_folder(const std::string& now);
    std::vector<std::string> copy_now(const std::vector<std::string>& ids);
    void offer_to_delete(const std::vector<std::string>& ids);
    void delete_originals(const std::string& title, Originals& originals);
    void move_book_folder();
    bool has_space(const std::string& title, const Path& folder, std::int64_t need);
    void show_failures(const std::vector<std::pair<std::string, std::string>>& failed);
    void cmd_book_folder();
    void cmd_delete_file();

    // app_commands.cpp
    void set_sort(const std::string& key, bool reverse);
    void scan();
    bool ask_folder();
    std::vector<std::string> add_file(const Path& path);      // returns the books
    void ask_changed(Scanner& scanner);
    void show_problems(const std::vector<Scanner::Problem>& problems);
    void edit_virtual(const std::string& old, const std::string& name, const std::string& query);
    void virtual_from_tags();
    void toggle_panel(bool Settings::*panel, int width);
    void cmd_add();
    void cmd_all_tags();
    void cmd_about();
    void cmd_about_book();
    void cmd_all_notes();
    void cmd_export();
    void cmd_pack();
    void cmd_notes();
    void cmd_read();
    void cmd_recent();
    void cmd_drafts();
    void cmd_folders();
    void cmd_language();
    void cmd_locate();
    void cmd_mark();
    void cmd_mark_all();
    void cmd_mouse();
    void cmd_rating();
    void cmd_remove();
    void cmd_removed();
    void cmd_reread();
    void cmd_scan();
    void cmd_sort();
    void cmd_status();
    void cmd_tags();
    void cmd_theme();
    void cmd_virtual();

    Disk& disk_;
    Path settings_file_;
    int colors_;
    Browser browser_;
    BookPanel details_;
    Focus focus_ = Focus::list;
    bool running_ = true;
    bool has_dornix_ = false;       // on this computer
    Path last_folder_;              // where the last file was chosen
    Path save_folder_;              // where the last file was saved

    std::string query_;
    std::set<std::string> marks_;
    Books base_;                    // the books of the open virtual library, sorted
    Books view_;                    // the ones that match the filter
    int at_ = 0, top_ = 0, page_ = 1;
    std::optional<std::pair<std::string, Json>> card_;      // of the selected book, read once

    std::string message_;
    bool message_is_error_ = false;
    std::chrono::steady_clock::time_point message_time_;

    // Where things are on the screen.
    std::vector<std::pair<int, int>> menu_places_;
    std::vector<Column> columns_;
    int left_ = 0, right_ = 1 << 20, status_y_ = 0, keys_y_ = -1;
};

}  // namespace dorli
