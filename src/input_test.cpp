#include "input_test.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "editor.h"
#include "screen.h"
#include "terminal.h"
#include "unicode.h"

namespace dorli {

namespace {

std::string describe(const Event& e) {
    switch (e.type) {
        case Event::Type::paste: return "Paste, bytes: " + std::to_string(e.text.size());
        case Event::Type::mouse:
            return "Mouse " + std::to_string(e.mouse.button) + (e.mouse.pressed ? " down " : " up ") +
                   std::to_string(e.mouse.x) + "," + std::to_string(e.mouse.y);
        case Event::Type::resize: return "Resize";
        default: return (e.typed ? "Character " : "Key ") + e.text;
    }
}

bool save(const std::string& path, const std::string& text) {
    std::ofstream file(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
    file << text;
    file.close();
    return file.good();
}

}  // namespace

int input_test(const std::string& path) {
    TextField title(TextField::Lines::one), note(TextField::Lines::many);
    TextField* active = &note;
    std::string last = "none";
    bool saved = false;
    {
        Terminal terminal;
        const auto [columns, rows] = terminal.size();
        Screen screen(columns, rows);
        while (true) {
            if (!terminal.waiting()) {
                const int w = screen.width(), h = screen.height();
                screen.clear();
                screen.hide_cursor();
                screen.frame(0, 0, w, h, "dorli-cpp: input test", {.bold = true});
                const Style field{.fg = 15, .bg = 4};
                const int one_line = std::max(2, w - 11);
                const auto draw_title = [&] { title.draw(screen, 9, 1, one_line, 1, field); };
                const auto draw_note = [&] { note.draw(screen, 2, 3, std::max(2, w - 4), std::max(1, h - 7), field); };
                screen.put(2, 1, "Line:", {}, w - 4);
                if (active == &title) {     // the field drawn last has the cursor
                    draw_note();
                    draw_title();
                } else {
                    draw_title();
                    draw_note();
                }
                screen.put(2, h - 3, "Last: " + last, {}, w - 4);
                screen.put(2, h - 2, "F2 save and exit   F6 other field   Ctrl+Z undo   Ctrl+Y redo   Esc exit", {}, w - 4);
                terminal.write(screen.update());
            }
            const Event e = terminal.read();
            last = describe(e);
            if (e.type == Event::Type::closed || e.is("Esc") || e.is("F10")) break;
            if (e.type == Event::Type::resize) {
                const auto [new_columns, new_rows] = terminal.size();
                screen.resize(new_columns, new_rows);
            } else if (e.is("F6")) {
                active = active == &title ? &note : &title;
            } else if (e.is("F2")) {
                saved = save(path, title.text() + "\n" + note.text());
                if (saved) break;
                last = "the file cannot be written: " + path;
            } else {
                active->handle(e);
            }
        }
    }
    if (saved) std::cout << "Saved: " << path << "\n";
    return 0;
}

}  // namespace dorli
