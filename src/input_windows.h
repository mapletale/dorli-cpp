// Keys of the Windows console. The structure repeats KEY_EVENT_RECORD, so this part is tested on every system.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "input.h"

namespace dorli {

struct ConsoleKey {
    bool down = true;
    std::uint16_t repeat = 1;
    std::uint16_t code = 0;         // virtual key code
    char16_t character = 0;
    std::uint32_t state = 0;        // dwControlKeyState
};

// Characters go through InputDecoder: a terminal may send its marks around a paste as if they were typed.
// The old console has no such marks. There, many characters that arrive at once are a paste.
class ConsoleDecoder {
public:
    // Everything that was waiting in the console at one moment.
    void feed(const std::vector<ConsoleKey>& keys);
    std::optional<Event> next();
    bool waiting() const { return !ready_.empty(); }
    void idle(int ms);
    int patience() const;

private:
    void take_ready();
    void send(std::string& text);

    InputDecoder decoder_;
    std::deque<Event> ready_;
    char16_t high_ = 0;             // the first half of a character outside the basic plane
};

}  // namespace dorli
