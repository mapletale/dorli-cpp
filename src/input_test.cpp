#include "input_test.h"

#include <algorithm>
#include <iostream>

#include "disk.h"
#include "drafts.h"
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

// Offers the text that was not saved the last time. Nothing is deleted without an answer.
void offer_draft(Terminal& terminal, Disk& disk, const Path& folder, const Json& place, TextField& note, Draft& current) {
    std::vector<SavedDraft> all = saved_drafts(folder);
    std::reverse(all.begin(), all.end());       // the last one first
    for (const SavedDraft& draft : all) {
        if (draft.place != place) continue;
        Screen screen(1, 1);
        while (true) {
            const auto [columns, rows] = terminal.size();
            screen.resize(columns, rows);
            screen.frame(0, 0, columns, rows, "A text that was not saved, " + draft.time, {.bold = true});
            TextField preview(TextField::Lines::many, draft.text);
            preview.handle(Event::key("C-Home"));
            preview.draw(screen, 2, 1, std::max(2, columns - 4), std::max(1, rows - 3), {});
            screen.hide_cursor();
            screen.put(2, rows - 2, "Enter - take it back   Del - delete it   Esc - leave it for later", {}, columns - 4);
            terminal.write(screen.update());
            const Event e = *terminal.read();
            if (e.type == Event::Type::closed || e.is("Esc")) return;
            if (e.is("Del")) {
                disk.remove(draft.file);
                break;
            }
            if (e.is("Enter")) {
                note.insert(draft.text);
                current.adopt(draft);       // the file stays until the text is saved
                return;
            }
        }
    }
}

}  // namespace

int input_test(const std::string& path) {
    TextField title(TextField::Lines::one), note(TextField::Lines::many);
    TextField* active = &note;
    std::string last = "none";
    std::string old_text;
    bool saved = false;
    Disk disk;
    const Path folder = data_dir() / "drafts";
    const Path target = std::filesystem::absolute(path_of(path));
    const Json place = {{"input-test", utf8_of(target)}};
    Draft draft(disk, folder, place);
    {
        Terminal terminal;
        offer_draft(terminal, disk, folder, place, note, draft);
        old_text = note.text();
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
                const std::string trouble = draft.problem().empty() ? "" : "   No draft: " + draft.problem();
                screen.put(2, h - 3, "Last: " + last + trouble, {}, w - 4);
                screen.put(2, h - 2, "F2 save and exit   F6 other field   Ctrl+Z undo   Ctrl+Y redo   Esc exit", {}, w - 4);
                terminal.write(screen.update());
            }
            const std::optional<Event> event = terminal.read(draft.patience());
            draft.tick();
            if (!event) continue;
            const Event& e = *event;
            last = describe(e);
            if (e.type == Event::Type::closed) {
                draft.flush();
                break;
            }
            if (e.is("Esc") || e.is("F10")) {
                if (!note.text().empty() || !title.text().empty()) draft.flush();
                break;
            }
            if (e.type == Event::Type::resize) {
                const auto [new_columns, new_rows] = terminal.size();
                screen.resize(new_columns, new_rows);
            } else if (e.is("F6")) {
                active = active == &title ? &note : &title;
            } else if (e.is("F2")) {
                try {
                    write_atomic(disk, target, title.text() + "\n" + note.text());
                    saved = true;
                    draft.discard();
                    break;
                } catch (const DiskError& error) {
                    if (saved) break;           // only the draft stays
                    last = std::string("not saved: ") + error.what();
                }
            } else {
                active->handle(e);
                if (note.text() != old_text) draft.change(old_text = note.text());
            }
        }
    }
    if (saved) std::cout << "Saved: " << path << "\n";
    return 0;
}

}  // namespace dorli
