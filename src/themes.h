// Colour themes. Colours are chosen from the xterm palette of 256 and brought down to 8, or to none, where a terminal
// has no more.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "screen.h"

namespace dorli {

enum class Role {
    text, dim, link, head, section, box, mark, selected, match, columns, sorted,
    menu, menu_hot, menu_selected, menu_selected_hot, menu_name,
    status, status_strong, status_filter, status_error, key_number, key_label,
    dialog, dialog_border, dialog_title, dialog_hot, input, input_active, button, button_selected,
    list_selected, folder, folder_selected, shadow, error, cursor
};
inline constexpr std::size_t role_count = static_cast<std::size_t>(Role::cursor) + 1;

struct Border {
    std::string_view top_left, top_right, bottom_left, bottom_right, across, down, left_tee, right_tee;
};

class Palette {
public:
    Palette() { apply("modern", false, 256); }
    // An unknown name gives the first theme. bold: accents are bold too; many terminals draw such letters badly.
    void apply(std::string_view name, bool bold, int colors);

    const std::string& name() const { return name_; }
    int colors() const { return colors_; }
    Style operator[](Role role) const { return styles_[static_cast<std::size_t>(role)]; }
    // "yellow", "green", "blue", "pink", "orange", "purple"
    Style highlight(std::string_view color) const;

    Border border;

private:
    std::string name_;
    int colors_ = 256;
    std::array<Style, role_count> styles_;
};

// The names and the titles (not translated yet) of the themes.
const std::vector<std::pair<std::string, std::string>>& theme_names();

// How many colours the terminal of the program has: 0, 8 or 256.
int terminal_colors();

}  // namespace dorli
