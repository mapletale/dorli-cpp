#include "input_windows.h"

#include <algorithm>
#include <string>

#include "unicode.h"

namespace dorli {

namespace {

constexpr std::uint32_t right_alt = 0x1, left_alt = 0x2, right_ctrl = 0x4, left_ctrl = 0x8, shift = 0x10;
constexpr std::uint16_t key_back = 0x08, key_tab = 0x09, key_enter = 0x0D, key_alt = 0x12, key_escape = 0x1B;

constexpr std::size_t many = 24;            // nobody types so many characters at once
constexpr std::size_t many_with_lines = 8;  // or so many with a line break among them

std::string_view key_name(std::uint16_t code) {
    switch (code) {
        case 0x21: return "PgUp";
        case 0x22: return "PgDn";
        case 0x23: return "End";
        case 0x24: return "Home";
        case 0x25: return "Left";
        case 0x26: return "Up";
        case 0x27: return "Right";
        case 0x28: return "Down";
        case 0x2D: return "Ins";
        case 0x2E: return "Del";
        case 0x0C: return "Center";
        default: return {};
    }
}

// The key as a named one, or nothing if it only gives a character.
std::string named(const ConsoleKey& k) {
    const bool ctrl = (k.state & (left_ctrl | right_ctrl)) != 0;
    const bool alt = (k.state & (left_alt | right_alt)) != 0;
    if (k.character == '\n') return {};      // a line break inside a pasted text comes as Ctrl+Enter or Ctrl+J
    const int bits = ((k.state & shift) ? 1 : 0) | (alt ? 2 : 0) | (ctrl ? 4 : 0);
    if (const std::string_view name = key_name(k.code); !name.empty()) return modifiers(bits) + std::string(name);
    if (k.code >= 0x70 && k.code <= 0x7B) return modifiers(bits) + "F" + std::to_string(k.code - 0x6F);
    // AltGr is Ctrl and Alt together: if it gives a character, the character was meant.
    if (ctrl && alt && k.character >= 0x20) return {};
    if (k.code == key_back) return bits & 2 ? "M-Backspace" : bits & 4 ? "C-Backspace" : "Backspace";
    if (k.code == key_tab && bits != 0) return modifiers(bits) + "Tab";
    if (k.code == key_enter && alt) return "M-Enter";
    if (k.code == 0x20 && ctrl) return "C-Space";
    const bool letter = k.code >= 'A' && k.code <= 'Z';
    if ((letter || (k.code >= '0' && k.code <= '9')) && (ctrl || alt)) {
        // The code does not depend on the layout, so Ctrl+S works in the Russian one too.
        const char c = static_cast<char>(letter ? k.code + 32 : k.code);
        if (ctrl) return modifiers(bits) + c;
        return std::string("M-") + ((bits & 1) && letter ? "S-" : "") + c;
    }
    return {};
}

}  // namespace

void ConsoleDecoder::take_ready() {
    while (auto e = decoder_.next()) ready_.push_back(std::move(*e));
}

// Characters that came one after another.
void ConsoleDecoder::send(std::string& text) {
    if (text.empty()) return;
    std::size_t characters = 0;
    for (const char c : text) characters += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    const std::string lines = unix_lines(text);
    const std::size_t line_break = lines.find('\n');
    const bool inner_break = line_break != std::string::npos && line_break + 1 < lines.size();
    const bool marked = text.find('\x1b') != std::string::npos || decoder_.patience() >= 0;
    if (!marked && (characters >= many || (inner_break && characters > many_with_lines))) {
        ready_.push_back(Event::paste(lines));
    } else {
        decoder_.feed(text);
        take_ready();
    }
    text.clear();
}

void ConsoleDecoder::feed(const std::vector<ConsoleKey>& keys) {
    std::string text;
    for (const ConsoleKey& k : keys) {
        // A character entered by its number with Alt comes when Alt is released.
        const bool by_number = !k.down && k.code == key_alt && k.character != 0;
        if (!k.down && !by_number) continue;
        const std::string name = by_number ? std::string() : named(k);
        const int times = std::max<int>(1, k.repeat);
        if (!name.empty()) {
            send(text);
            for (int i = 0; i < times; ++i) ready_.push_back(Event::key(name));
            continue;
        }
        const char16_t c = k.character;
        if (c == 0) continue;
        if (c >= 0xD800 && c < 0xDC00) {
            if (high_ != 0) append_utf8(text, 0xFFFD);
            high_ = c;
            continue;
        }
        char32_t cp = c;
        if (c >= 0xDC00 && c < 0xE000) {
            cp = high_ != 0 ? 0x10000 + ((static_cast<char32_t>(high_) - 0xD800) << 10) + (c - 0xDC00) : 0xFFFD;
        } else if (high_ != 0) {
            append_utf8(text, 0xFFFD);
        }
        high_ = 0;
        const bool alt = !by_number && (k.state & (left_alt | right_alt)) != 0 &&
                         (k.state & (left_ctrl | right_ctrl)) == 0;
        if (alt && k.code != key_escape) text += '\x1b';
        for (int i = 0; i < times; ++i) append_utf8(text, cp);
    }
    send(text);
}

std::optional<Event> ConsoleDecoder::next() {
    if (ready_.empty()) return std::nullopt;
    Event e = std::move(ready_.front());
    ready_.pop_front();
    return e;
}

void ConsoleDecoder::idle(int ms) {
    decoder_.idle(ms);
    take_ready();
}

int ConsoleDecoder::patience() const { return decoder_.patience(); }

}  // namespace dorli
