// A terminal and a desktop for tests of the windows: the keys come from a list, the picture is kept.
#pragma once

#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include <thread>

#include "app.h"
#include "text.h"

struct FakeConsole : dorli::Console {
    int w = 80, h = 24;
    std::deque<dorli::Event> events;
    std::function<void(std::size_t left)> look;     // called when the program waits for an event
    bool mouse = false;
    int written = 0;
    int patience = 0, asked = 0;                    // Esc is pressed when the program has worked for so many calls; 0: never

    std::pair<int, int> size() const override { return {w, h}; }
    void write(std::string_view) override { ++written; }
    bool waiting() override { return false; }       // so that every picture is drawn
    void use_mouse(bool on) override { mouse = on; }
    // When the list ends, the terminal is closed. While the program works, only the key "Stop" is given to it: it is Esc.
    std::optional<dorli::Event> read(int timeout) override {
        if (look) look(events.size());
        if (timeout == 0 || timeout == 100) {       // see Ui::wait()
            if (timeout) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (patience > 0 && ++asked > patience) {
                asked = 0;
                return dorli::Event::key("Esc");
            }
            if (events.empty() || !events.front().is("Stop")) return std::nullopt;
            events.pop_front();
            return dorli::Event::key("Esc");
        }
        asked = 0;
        if (events.empty()) return dorli::Event::of(dorli::Event::Type::closed);
        dorli::Event e = events.front();
        events.pop_front();
        return e;
    }

    // Names of keys between spaces; 'text' is typed letter by letter.
    void press(const std::string& keys) {
        for (std::size_t i = 0; i < keys.size();) {
            if (keys[i] == ' ') {
                ++i;
            } else if (keys[i] == '\'') {
                const std::size_t end = keys.find('\'', i + 1);
                for (const char32_t c : dorli::from_utf8(keys.substr(i + 1, end - i - 1))) {
                    events.push_back(dorli::Event::character(dorli::to_utf8(dorli::Text(1, c))));
                }
                i = end + 1;
            } else {
                const std::size_t end = std::min(keys.find(' ', i), keys.size());
                events.push_back(dorli::Event::key(keys.substr(i, end - i)));
                i = end;
            }
        }
    }
    void click(int x, int y, int button = 0) {
        for (const bool down : {true, false}) {
            dorli::Event e = dorli::Event::of(dorli::Event::Type::mouse);
            e.mouse = {x, y, button, down, false};
            events.push_back(e);
        }
    }
};

struct FakeDesktop : dorli::Desktop {
    std::string clipboard;
    std::vector<dorli::Path> opened;
    bool has_programs = true;
    bool open(const dorli::Path& file) override {
        opened.push_back(file);
        return has_programs;
    }
    bool copy(const std::string& text) override {
        clipboard = text;
        return true;
    }
    std::optional<std::string> paste() override { return clipboard; }
};

inline std::string picture(const dorli::Screen& screen) {
    std::string out;
    for (int y = 0; y < screen.height(); ++y) out += screen.row(y) + "\n";
    return out;
}
