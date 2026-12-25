// The real terminal: raw mode, its size, reading and writing. One implementation for each kind of system.
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "input.h"

namespace dorli {

class TerminalError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Terminal {
public:
    // Throws TerminalError if the input or the output is not a terminal.
    Terminal();
    // Gives the terminal back as it was.
    ~Terminal();
    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    std::pair<int, int> size() const;       // columns, rows
    void write(std::string_view text);

    // The next event, or nothing after so many milliseconds; -1: wait for ever.
    // Event::Type::closed means that the window is being closed: save everything and leave.
    std::optional<Event> read(int timeout = -1);
    // Is there an event already? The picture is drawn once after a series of keys.
    bool waiting();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// What both kinds of systems send to the terminal at the start and at the end.
inline constexpr std::string_view terminal_start =
    "\x1b[?1049h"                       // another screen, so that the old one comes back at the end
    "\x1b[?7l"                          // no line wrapping
    "\x1b[?2004h"                       // marks around pasted text
    "\x1b[?1000h\x1b[?1002h\x1b[?1006h" // the mouse
    "\x1b[?25l";
inline constexpr std::string_view terminal_end =
    "\x1b[0m\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?2004l\x1b[?7h\x1b[?25h\x1b[?1049l";

}  // namespace dorli
