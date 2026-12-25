// Keys, pasted text and the mouse, decoded from what a terminal sends.
#pragma once

#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace dorli {

struct Mouse {
    int x = 0, y = 0;           // from 0
    int button = 0;             // 0 left, 1 middle, 2 right, 64 wheel up, 65 wheel down
    bool pressed = false;
    bool moved = false;
};

struct Event {
    enum class Type { key, paste, mouse, resize, closed };
    Type type = Type::key;
    // For key: "a", "Я" (what was typed), or a name: "Enter", "Esc", "F1", "C-s", "M-x", "S-F7", "C-S-Left".
    // For paste: the text, with \n between lines.
    std::string text;
    Mouse mouse{};
    // The key gives a character to type, and is not a name of a key.
    bool typed = false;

    static Event key(std::string name) { return {Type::key, std::move(name), {}, false}; }
    static Event character(std::string text) { return {Type::key, std::move(text), {}, true}; }
    static Event paste(std::string text) { return {Type::paste, std::move(text), {}, false}; }
    static Event of(Type type) { return {type, {}, {}, false}; }
    bool is(std::string_view name) const { return type == Type::key && text == name; }
};

// \r\n and \r become \n.
std::string unix_lines(std::string_view text);

// "C-M-S-" from the bits Shift 1, Alt 2, Ctrl 4.
std::string modifiers(int bits);

// Turns bytes into events. Bytes may come in any pieces. What can still go on (a single Esc, half a letter, a paste
// without its end) is held back until more comes or idle() says that nothing did.
class InputDecoder {
public:
    static constexpr int escape_ms = 50;        // Esc alone, if nothing follows it for so long
    static constexpr int lost_ms = 2000;        // the end of a paste or of a letter will not come any more

    void feed(std::string_view bytes);
    std::optional<Event> next();
    bool waiting() const { return !ready_.empty(); }

    // Nothing has come for so many milliseconds.
    void idle(int ms);
    // How long to wait before idle() has something to do; -1: for ever.
    int patience() const;

private:
    void parse();
    std::size_t parse_one(bool last_chance);
    std::size_t parse_escape(bool last_chance);
    void control_sequence(std::string_view body);
    void push(Event e) { ready_.push_back(std::move(e)); }

    std::string buffer_;
    std::size_t searched_ = 0;      // bytes of an unfinished paste where its end is not
    bool pasting_ = false;
    std::deque<Event> ready_;
};

}  // namespace dorli
