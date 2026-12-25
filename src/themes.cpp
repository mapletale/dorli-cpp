#include "themes.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "translation.h"

namespace dorli {

namespace {

struct Pair {
    std::int16_t fg, bg;
};
struct Theme {
    const char *name, *title;
    bool double_lines;
    std::array<Pair, role_count> colors;        // in the order of Role
};
// Numbers of the xterm palette; -1 is the colour of the terminal itself.
constexpr std::array<Theme, 4> themes = {{
    {"modern", to_translate("Modern dark"), false, {{
        {252, 235}, {244, 235}, {117, 235}, {215, 235}, {80, 235}, {66, 235}, {214, 235}, {255, 24}, {16, 179},
        {245, 236}, {214, 236}, {250, 237}, {214, 237}, {255, 31}, {226, 31}, {243, 237}, {250, 238}, {255, 238},
        {16, 214}, {16, 167}, {214, 235}, {250, 237}, {252, 238}, {39, 238}, {214, 238}, {214, 238}, {255, 235},
        {255, 24}, {252, 240}, {255, 31}, {255, 31}, {117, 238}, {255, 31}, {242, 233}, {255, 124}, {16, 214}}}},
    {"lexicon", to_translate("Classic (Lexicon)"), true, {{
        {15, 4}, {7, 4}, {11, 4}, {13, 4}, {14, 4}, {6, 4}, {11, 4}, {0, 6}, {0, 3}, {0, 6}, {1, 6}, {0, 6},
        {15, 6}, {15, 0}, {11, 0}, {8, 6}, {0, 6}, {15, 6}, {15, 1}, {11, 1}, {15, 0}, {0, 6}, {0, 7}, {15, 7},
        {1, 7}, {1, 7}, {15, 4}, {11, 4}, {0, 6}, {15, 2}, {15, 0}, {4, 7}, {11, 0}, {8, 0}, {15, 1}, {0, 11}}}},
    {"light", to_translate("Light"), false, {{
        {236, 255}, {245, 255}, {25, 255}, {130, 255}, {24, 255}, {110, 255}, {25, 255}, {232, 153}, {232, 222},
        {242, 253}, {160, 253}, {236, 252}, {25, 252}, {255, 25}, {229, 25}, {246, 252}, {236, 252}, {232, 252},
        {255, 25}, {255, 160}, {25, 255}, {236, 252}, {236, 254}, {25, 254}, {25, 254}, {25, 254}, {232, 255},
        {232, 153}, {236, 251}, {255, 25}, {255, 25}, {25, 254}, {255, 25}, {245, 250}, {255, 160}, {255, 166}}}},
    {"terminal", to_translate("Terminal colors"), false, {{
        {-1, -1}, {8, -1}, {4, -1}, {3, -1}, {6, -1}, {6, -1}, {3, -1}, {0, 7}, {0, 3}, {0, 7}, {1, 7}, {0, 7},
        {1, 7}, {7, 4}, {3, 4}, {8, 7}, {0, 7}, {0, 7}, {0, 3}, {7, 1}, {-1, -1}, {0, 6}, {0, 7}, {4, 7}, {1, 7},
        {1, 7}, {7, 0}, {7, 4}, {0, 6}, {7, 4}, {7, 4}, {4, 7}, {3, 4}, {8, 0}, {7, 1}, {0, 3}}}},
}};

struct Highlight {
    const char* name;
    std::int16_t fg, bg, fg8, bg8;      // the second pair is for terminals with 8 colours
};
constexpr std::array<Highlight, 6> highlights = {{{"yellow", 16, 222, 0, 3},
                                                  {"green", 16, 151, 0, 2},
                                                  {"blue", 16, 117, 7, 4},
                                                  {"pink", 16, 218, 7, 5},
                                                  {"orange", 16, 215, 7, 1},
                                                  {"purple", 16, 183, 0, 6}}};

struct Rgb {
    int r, g, b;
};

Rgb rgb(int n) {
    if (n >= 232) return {8 + (n - 232) * 10, 8 + (n - 232) * 10, 8 + (n - 232) * 10};
    constexpr std::array<int, 6> steps = {0, 95, 135, 175, 215, 255};
    const auto step = [&](int i) { return steps[static_cast<std::size_t>(i % 6)]; };
    n -= 16;
    return {step(n / 36), step(n / 6), step(n)};
}

struct Basic {
    std::int16_t color;
    bool bright;
};

// The nearest of the 8 basic colours. Bright letters are drawn bold there.
Basic to_basic(int n, bool background) {
    if (n < 8) return {static_cast<std::int16_t>(n), false};
    if (n < 16) return {static_cast<std::int16_t>(n - 8), !background};
    const Rgb c = rgb(n);
    if (n >= 232) {
        if (c.r < 60) return {0, false};
        if (c.r < 140) return {0, !background};
        return {7, c.r >= 200 && !background};
    }
    constexpr std::array<Rgb, 8> basic = {
        {{0, 0, 0}, {205, 0, 0}, {0, 205, 0}, {205, 205, 0}, {0, 0, 238}, {205, 0, 205}, {0, 205, 205}, {229, 229, 229}}};
    const auto distance = [&](const Rgb& o) {
        return (o.r - c.r) * (o.r - c.r) + (o.g - c.g) * (o.g - c.g) + (o.b - c.b) * (o.b - c.b);
    };
    const auto best = std::min_element(basic.begin(), basic.end(),
                                       [&](const Rgb& a, const Rgb& b) { return distance(a) < distance(b); });
    return {static_cast<std::int16_t>(best - basic.begin()), std::max({c.r, c.g, c.b}) > 200 && !background};
}

Style basic_style(int fg, int bg) {
    const Basic f = to_basic(fg, false), b = to_basic(bg, true);
    Style out{f.color, b.color, f.bright};
    if (out.fg == out.bg && out.fg >= 0) out.fg = out.bg == 0 ? 7 : 0;
    return out;
}

// Without colours: reverse video for bars and what is selected, bold and underlined letters for the rest.
Style plain_style(Role role) {
    switch (role) {
        case Role::menu:
        case Role::menu_name:
        case Role::status:
        case Role::key_label:
        case Role::columns:
        case Role::selected:
        case Role::input_active:
        case Role::list_selected:
        case Role::cursor: return {.reverse = true};
        case Role::status_strong:
        case Role::sorted:
        case Role::button_selected:
        case Role::folder_selected:
        case Role::error: return {.bold = true, .reverse = true};
        case Role::menu_hot: return {.bold = true, .reverse = true, .underline = true};
        case Role::menu_selected_hot:
        case Role::dialog_hot: return {.bold = true, .underline = true};
        case Role::mark:
        case Role::box:
        case Role::status_filter:
        case Role::status_error:
        case Role::key_number:
        case Role::dialog_border:
        case Role::dialog_title:
        case Role::folder: return {.bold = true};
        case Role::link:
        case Role::input:
        case Role::match: return {.underline = true};
        default: return {};
    }
}

}  // namespace

const std::vector<std::pair<std::string, std::string>>& theme_names() {
    static const auto all = [] {
        std::vector<std::pair<std::string, std::string>> out;
        for (const Theme& t : themes) out.emplace_back(t.name, t.title);
        return out;
    }();
    return all;
}

void Palette::apply(std::string_view name, bool bold, int colors) {
    const auto found = std::find_if(themes.begin(), themes.end(), [&](const Theme& t) { return t.name == name; });
    const Theme& theme = found == themes.end() ? themes.front() : *found;
    name_ = theme.name;
    colors_ = colors;
    border = theme.double_lines ? Border{"╔", "╗", "╚", "╝", "═", "║", "╟", "╢"} : Border{"┌", "┐", "└", "┘", "─", "│", "├", "┤"};
    for (std::size_t i = 0; i < role_count; ++i) {
        const auto role = static_cast<Role>(i);
        const Pair c = theme.colors[i];
        Style& s = styles_[i];
        s = colors == 0 ? plain_style(role) : colors < 256 ? basic_style(c.fg, c.bg) : Style{c.fg, c.bg};
        const bool accent = plain_style(role).bold;
        if (bold && accent) s.bold = true;
    }
}

Style Palette::highlight(std::string_view color) const {
    const auto found = std::find_if(highlights.begin(), highlights.end(), [&](const Highlight& h) { return h.name == color; });
    const Highlight& h = found == highlights.end() ? highlights.front() : *found;
    if (colors_ == 0) return {.underline = true};
    if (colors_ >= 256) return {h.fg, h.bg};
    if ((*this)[Role::text].bg == h.bg8) return {h.bg8, 7};
    return {h.fg8, h.bg8};
}

int terminal_colors() {
    const auto environment = [](const char* name) {
        const char* value = std::getenv(name);
        return std::string(value ? value : "");
    };
    if (!environment("NO_COLOR").empty()) return 0;
#ifdef _WIN32
    return 256;
#else
    if (!environment("COLORTERM").empty()) return 256;
    const std::string term = environment("TERM");
    const auto any = [&](std::initializer_list<const char*> parts) {
        return std::any_of(parts.begin(), parts.end(), [&](const char* p) { return term.find(p) != term.npos; });
    };
    if (any({"256", "direct", "kitty", "alacritty", "ghostty", "foot", "wezterm"})) return 256;
    if (term.empty() || any({"vt1", "vt2", "dumb", "mono", "-m"})) return 0;
    return 8;
#endif
}

}  // namespace dorli
