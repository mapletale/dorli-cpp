#include "input.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>
#include <vector>

#include "unicode.h"

namespace dorli {

namespace {

constexpr std::string_view paste_end = "\x1b[201~";
constexpr std::size_t longest_sequence = 64;

std::string control_name(unsigned char c) {
    switch (c) {
        case 0: return "C-Space";
        case '\r':
        case '\n': return "Enter";
        case '\t': return "Tab";
        case 8:
        case 127: return "Backspace";
        case 0x1b: return "Esc";
        case 0x1c: return "C-\\";
        case 0x1d: return "C-]";
        case 0x1e: return "C-^";
        case 0x1f: return "C-_";
        default: return std::string("C-") + static_cast<char>(c + 96);
    }
}

std::string alt_name(char32_t cp) {
    if (cp < 0x20 || cp == 0x7F) return "M-" + control_name(static_cast<unsigned char>(cp));
    cp = to_latin(cp);
    std::string name = "M-";
    if (cp >= 'A' && cp <= 'Z') {
        name += "S-";
        cp += 32;
    }
    append_utf8(name, cp);
    return name;
}

std::string_view final_name(char c) {
    switch (c) {
        case 'A': return "Up";
        case 'B': return "Down";
        case 'C': return "Right";
        case 'D': return "Left";
        case 'E': return "Center";
        case 'F': return "End";
        case 'H': return "Home";
        case 'P': return "F1";
        case 'Q': return "F2";
        case 'R': return "F3";
        case 'S': return "F4";
        default: return {};
    }
}

std::string_view tilde_name(int n) {
    static constexpr std::array<std::pair<int, std::string_view>, 22> names{{
        {1, "Home"}, {2, "Ins"}, {3, "Del"}, {4, "End"}, {5, "PgUp"}, {6, "PgDn"}, {7, "Home"}, {8, "End"},
        {11, "F1"}, {12, "F2"}, {13, "F3"}, {14, "F4"}, {15, "F5"}, {17, "F6"}, {18, "F7"}, {19, "F8"},
        {20, "F9"}, {21, "F10"}, {23, "F11"}, {24, "F12"}, {25, "S-F1"}, {26, "S-F2"},
    }};
    for (const auto& [number, name] : names) {
        if (number == n) return name;
    }
    return {};
}

std::vector<int> numbers(std::string_view params) {
    std::vector<int> out;
    while (true) {
        const std::size_t end = params.find(';');
        const std::string_view part = params.substr(0, end);
        int n = 0;
        std::from_chars(part.data(), part.data() + part.size(), n);     // "3:1" gives 3
        out.push_back(n);
        if (end == std::string_view::npos) return out;
        params.remove_prefix(end + 1);
    }
}

// A key given by its code point, as xterm (modifyOtherKeys) and kitty can send them.
Event coded_key(int code, int bits) {
    const auto cp = static_cast<char32_t>(code);
    std::string text;
    if (cp < 0x20 || cp == 0x7F) {
        return Event::key(modifiers(bits) + control_name(static_cast<unsigned char>(cp)));
    }
    if ((bits & 6) == 0) {
        append_utf8(text, cp);
        return Event::character(text);
    }
    append_utf8(text, to_latin(cp));
    return Event::key(modifiers(bits) + text);
}

}  // namespace

std::string unix_lines(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            out += '\n';
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
        } else {
            out += text[i];
        }
    }
    return out;
}

std::string modifiers(int bits) {
    std::string out;
    if (bits & 4) out += "C-";
    if (bits & 2) out += "M-";
    if (bits & 1) out += "S-";
    return out;
}

void InputDecoder::feed(std::string_view bytes) {
    buffer_ += bytes;
    parse();
}

std::optional<Event> InputDecoder::next() {
    if (ready_.empty()) return std::nullopt;
    Event e = std::move(ready_.front());
    ready_.pop_front();
    return e;
}

int InputDecoder::patience() const {
    if (pasting_) return lost_ms;
    if (buffer_.empty()) return -1;
    return buffer_[0] == '\x1b' ? escape_ms : lost_ms;
}

void InputDecoder::idle(int ms) {
    if (patience() < 0 || ms < patience()) return;
    if (pasting_) {
        pasting_ = false;
        searched_ = 0;
        if (!buffer_.empty()) push(Event::paste(valid_utf8(unix_lines(buffer_))));
        buffer_.clear();
        return;
    }
    const std::size_t used = parse_one(true);
    buffer_.erase(0, used);
    parse();
}

void InputDecoder::parse() {
    std::size_t done = 0;
    // The buffer is cut once at the end: a large text typed or pasted without marks stays linear.
    std::string rest = std::move(buffer_);
    while (true) {
        buffer_.assign(rest, done, pasting_ ? std::string::npos : longest_sequence);
        if (pasting_) {
            const std::size_t end = buffer_.find(paste_end, searched_);
            if (end == std::string::npos) {
                searched_ = buffer_.size() - std::min(buffer_.size(), paste_end.size() - 1);
                return;
            }
            push(Event::paste(valid_utf8(unix_lines(std::string_view(buffer_).substr(0, end)))));
            pasting_ = false;
            searched_ = 0;
            done += end + paste_end.size();
            continue;
        }
        const std::size_t used = buffer_.empty() ? 0 : parse_one(false);
        if (used == 0) break;
        done += used;
    }
    buffer_ = rest.substr(done);
}

// One event from the start of the buffer. Returns the bytes used, 0 if more are needed.
std::size_t InputDecoder::parse_one(bool last_chance) {
    const auto first = static_cast<unsigned char>(buffer_[0]);
    if (first == 0x1b) return parse_escape(last_chance);
    if (first < 0x20 || first == 0x7F) {
        push(Event::key(control_name(first)));
        return 1;
    }
    const std::size_t need = utf8_length(first);
    if (need > buffer_.size() && !last_chance) {
        const bool can_go_on = std::all_of(buffer_.begin() + 1, buffer_.end(), [](char c) {
            return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
        });
        if (can_go_on) return 0;
    }
    const CodePoint cp = decode(buffer_, 0);
    std::string text;
    append_utf8(text, cp.value);
    push(Event::character(text));
    return cp.size;
}

std::size_t InputDecoder::parse_escape(bool last_chance) {
    if (buffer_.size() == 1) {
        if (!last_chance) return 0;
        push(Event::key("Esc"));
        return 1;
    }
    const char second = buffer_[1];
    if (second == '\x1b') {         // Esc pressed twice, or Esc and then a key with a sequence of its own
        push(Event::key("Esc"));
        return 1;
    }
    if (second == 'O') {
        if (buffer_.size() == 2) {
            if (!last_chance) return 0;
            push(Event::key(alt_name('O')));
            return 2;
        }
        const std::string_view name = final_name(buffer_[2]);
        if (!name.empty()) push(Event::key(std::string(name)));
        return 3;
    }
    if (second == '[') {
        std::size_t end = 2;
        const auto at = [&](std::size_t i) { return static_cast<unsigned char>(buffer_[i]); };
        while (end < buffer_.size() && at(end) >= 0x20 && at(end) < 0x40) ++end;
        if (end == buffer_.size() && end < longest_sequence) {
            if (!last_chance) return 0;
            if (end == 2) push(Event::key(alt_name('[')));
            return end;
        }
        if (end == buffer_.size() || at(end) < 0x40 || at(end) >= 0x7F) {
            return end;             // broken off: what follows is read from its start
        }
        control_sequence(std::string_view(buffer_).substr(2, end - 1));
        return end + 1;
    }
    const auto lead = static_cast<unsigned char>(second);
    if (utf8_length(lead) > buffer_.size() - 1 && !last_chance) return 0;
    const CodePoint cp = decode(buffer_, 1);
    push(Event::key(alt_name(cp.value)));
    return 1 + cp.size;
}

void InputDecoder::control_sequence(std::string_view body) {
    const char last = body.back();
    std::string_view params = body.substr(0, body.size() - 1);
    if (!params.empty() && params[0] == '<' && (last == 'M' || last == 'm')) {
        const std::vector<int> n = numbers(params.substr(1));
        if (n.size() < 3) return;
        Event e = Event::of(Event::Type::mouse);
        e.mouse.button = n[0] & ~(4 | 8 | 16 | 32);
        e.mouse.moved = (n[0] & 32) != 0;
        e.mouse.x = std::max(0, n[1] - 1);
        e.mouse.y = std::max(0, n[2] - 1);
        e.mouse.pressed = last == 'M';
        push(std::move(e));
        return;
    }
    const std::vector<int> n = numbers(params);
    const int bits = n.size() > 1 && n[1] > 0 ? (n[1] - 1) & 7 : 0;
    if (last == '~') {
        if (n[0] == 200) {
            pasting_ = true;
            return;
        }
        if (n[0] == 27 && n.size() > 2) {
            push(coded_key(n[2], bits));
            return;
        }
        const std::string_view name = tilde_name(n[0]);
        if (!name.empty()) push(Event::key(modifiers(bits) + std::string(name)));
    } else if (last == 'Z') {
        push(Event::key("S-Tab"));
    } else if (last == 'u') {
        push(coded_key(n[0], bits));
    } else if (const std::string_view name = final_name(last); !name.empty()) {
        push(Event::key(modifiers(bits) + std::string(name)));
    }
}

}  // namespace dorli
