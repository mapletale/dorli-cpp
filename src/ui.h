// What all the windows are made of: drawing in the colours of the theme, questions, lists, fields.
//
// A window draws itself anew after every event; only the difference is sent to the terminal. Windows lie one over
// another: a dialog first calls the function that draws what is under it, see Under.
#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "desktop.h"
#include "disk.h"
#include "drafts.h"
#include "editor.h"
#include "json.h"
#include "layout.h"
#include "screen.h"
#include "terminal.h"
#include "themes.h"

namespace dorli {

// Thrown when the terminal is being closed: every window on the way out saves what it holds.
struct Closed {};

// "&File": the letter after "&" chooses it.
struct Label {
    std::string text;
    std::size_t hot = std::string::npos;        // where the letter is
    std::string letter() const;
};
Label label_of(std::string_view text);
// Is it the key of this letter, in any keyboard layout?
bool hot_matches(const Event& e, const std::string& letter);
// "C-S-Left" -> "Ctrl+Shift+Left"
std::string key_name(std::string key);

class Ui {
public:
    struct Box {
        int x, y, w, h;
    };
    struct Item {
        std::string text;
        bool special = false;           // drawn like a folder
    };
    struct Mark {
        std::string sign, text;
    };
    struct Field {
        std::string label, value;
    };

    Ui(Console& console, Desktop& desktop, Disk& disk, Path drafts);

    Palette palette;
    Screen screen;
    Desktop& desktop;
    int width() const { return screen.width(); }
    int height() const { return screen.height(); }

    // ---------------------------------------------------------- what lies under the dialogs
    // While it lives, this function draws the background.
    class Under {
    public:
        Under(Ui& ui, std::function<void()> draw) : ui_(ui), old_(std::exchange(ui.background_, std::move(draw))) {}
        ~Under() { ui_.background_ = std::move(old_); }
        Under(const Under&) = delete;
        Under& operator=(const Under&) = delete;

    private:
        Ui& ui_;
        std::function<void()> old_;
    };
    void draw_background();

    // ---------------------------------------------------------- drawing
    // Returns the columns taken. max: columns at most, up to the edge of the window if it is not given.
    int put(int x, int y, std::string_view text, Style style, int max = 1 << 20);
    int put(int x, int y, std::string_view text, Role role, int max = 1 << 20) { return put(x, y, text, palette[role], max); }
    int put_label(int x, int y, const Label& label, Style style, Style hot, int max = 1 << 20);
    void fill(int x, int y, int w, Role role) { screen.fill(x, y, w, palette[role]); }
    void frame(const Box& box, std::string_view title, Role role = Role::dialog, Role border = Role::dialog_border,
               Role heading = Role::dialog_title);
    void scroll_bar(int x, int y, int h, int top, int total);
    // chosen: the link under the keyboard. The links that are a part of the filter in use are marked.
    void put_line(int x, int y, const Line& line, int w, bool selected = false, std::string_view filter = {},
                  std::string_view chosen = {});
    Box centered(int w, int h) const;
    // Sends the picture to the terminal, unless more keys are waiting.
    void show();
    // Are there more events? Then nobody would see the next picture.
    bool busy() { return !pushed_.empty() || console_.waiting(); }

    // ---------------------------------------------------------- events
    // Waits for an event. Throws Closed.
    Event read();
    // An event that has come already. Throws Closed.
    std::optional<Event> poll();
    // Read before anything from the terminal.
    void push(Event e) { pushed_.push_back(std::move(e)); }
    // Work for the time when the user does nothing, also under a dialog. Later work takes the place of the earlier one.
    void do_later(std::chrono::milliseconds delay, std::function<void()> work) {
        later_ = {std::chrono::steady_clock::now() + delay, std::move(work)};
    }
    void forget_later() { later_.reset(); }
    static bool clicked(const Event& e) {
        return e.type == Event::Type::mouse && e.mouse.button == 0 && e.mouse.pressed && !e.mouse.moved;
    }
    // Rows to scroll by the wheel, or 0.
    static int wheel(const Event& e);
    // Is this click the second one of a quick pair at the same place? place: anything that names it.
    bool is_double(const std::string& place);
    void use_mouse(bool on) { console_.use_mouse(on); }

    // ---------------------------------------------------------- dialogs
    void message(const std::string& title, const std::string& text, bool error = false);
    // Buttons are English texts marked with to_translate(): their letters work in every language. Returns the number
    // of the button, -1 for Esc.
    int ask(const std::string& title, const std::string& text, const std::vector<const char*>& buttons, int selected = 0);
    bool confirm(const std::string& title, const std::string& text, bool yes = true);
    std::optional<std::size_t> choose(const std::string& title, const std::vector<Item>& items, std::size_t selected = 0,
                                      const std::string& hint = "", bool filter = false);
    // A list with marks. toggle() and add() act at once, then rows() is called again. The list ends if toggle() returns
    // true.
    void check_list(const std::string& title, const std::function<std::vector<Mark>()>& rows,
                    const std::function<bool(std::size_t)>& toggle, const std::function<void(const std::string&)>& add,
                    const std::string& hint);
    // One line for each field. save() puts the values in their place; if it throws, the user is told and the values
    // stay in the window. place: where the first value belongs, see drafts.h; what is typed is then kept as a draft.
    std::optional<std::vector<std::string>> form(const std::string& title, const std::vector<Field>& fields, int width = 60,
                                                 const std::function<void(const std::vector<std::string>&)>& save = {},
                                                 const Json& place = nullptr);
    std::optional<std::string> prompt(const std::string& title, const std::string& label, const std::string& value = "",
                                      int width = 60);
    // The same for a text of many lines.
    void edit_text(const std::string& title, const std::string& text, const Json& place,
                   const std::function<void(const std::string&)>& save);
    // go: a letter, or "Enter", that closes the window too; returns true if it was pressed. beside: a row that is not covered.
    bool view_text(const std::string& title, const std::string& text, const std::string& hint = "", const std::string& go = "",
                   std::optional<int> beside = std::nullopt);
    // The window with this text stays until done(). False if the user has pressed Esc.
    bool wait(const std::string& title, const std::function<std::string()>& text, const std::function<bool()>& done);
    void progress(const std::string& title, const std::string& what, std::size_t done, std::size_t total);
    // accept tells which files are listed. folders: a folder is chosen.
    std::optional<Path> choose_file(const std::string& title, const Path& start, bool folders,
                                    const std::function<bool(const std::string&)>& accept = {});

    // Copies to the clipboard of the system, or asks the terminal to do it.
    bool copy(const std::string& text);

    Path top_folder;        // files are chosen and saved only inside of it; empty: the whole disk

private:
    std::optional<Event> next(int timeout);
    std::optional<SavedDraft> offer_draft(const std::string& title, const Json& place, const std::string& now);
    TextField field(TextField::Lines lines, const std::string& text);

    Console& console_;
    Disk& disk_;
    Path drafts_;
    std::function<void()> background_;
    std::vector<Event> pushed_;
    struct Later {
        std::chrono::steady_clock::time_point time;
        std::function<void()> work;
    };
    std::optional<Later> later_;
    Draft* draft_ = nullptr;            // written while the user thinks
    std::chrono::steady_clock::time_point clicked_{};
    std::string clicked_place_;
};

}  // namespace dorli
