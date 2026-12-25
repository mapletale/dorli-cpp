#include <windows.h>

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "input_windows.h"
#include "terminal.h"

namespace dorli {

namespace {

using Clock = std::chrono::steady_clock;

int passed(Clock::time_point since) {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count());
}

HANDLE close_event = nullptr;       // the window is being closed
HANDLE done_event = nullptr;        // everything is saved

// Runs in a thread of its own. Windows ends the program as soon as this returns, so it waits for the saving.
BOOL WINAPI on_control(DWORD kind) {
    if (kind == CTRL_C_EVENT || kind == CTRL_BREAK_EVENT) return TRUE;
    SetEvent(close_event);
    WaitForSingleObject(done_event, 10000);
    return TRUE;
}

}  // namespace

struct Terminal::Impl {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD in_mode = 0, out_mode = 0;
    ConsoleDecoder decoder;
    Clock::time_point last = Clock::now();      // when keys came
    std::vector<Event> others;          // mouse events, in the order in which they came
    DWORD buttons = 0;
    bool closed = false, resized = false;
    std::pair<int, int> known{0, 0};    // the size of the window that the program knows

    std::pair<int, int> size() const {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!GetConsoleScreenBufferInfo(out, &info)) return {80, 24};
        return {info.srWindow.Right - info.srWindow.Left + 1, info.srWindow.Bottom - info.srWindow.Top + 1};
    }

    // The console also reports a change when only its buffer is another one, for example for another screen.
    bool new_size() {
        if (resized && size() == known) resized = false;
        return resized;
    }

    bool take_records() {
        std::vector<ConsoleKey> keys;
        DWORD count = 0;
        while (GetNumberOfConsoleInputEvents(in, &count) && count > 0) {
            std::vector<INPUT_RECORD> records(std::min<DWORD>(count, 4096));
            DWORD got = 0;
            if (!ReadConsoleInputW(in, records.data(), static_cast<DWORD>(records.size()), &got)) {
                closed = true;
                return true;
            }
            records.resize(got);
            for (const INPUT_RECORD& r : records) {
                if (r.EventType == KEY_EVENT) {
                    const KEY_EVENT_RECORD& k = r.Event.KeyEvent;
                    keys.push_back({k.bKeyDown != 0, k.wRepeatCount, k.wVirtualKeyCode,
                                    static_cast<char16_t>(k.uChar.UnicodeChar),
                                    static_cast<std::uint32_t>(k.dwControlKeyState)});
                } else if (r.EventType == WINDOW_BUFFER_SIZE_EVENT) {
                    resized = true;
                } else if (r.EventType == MOUSE_EVENT) {
                    take_mouse(r.Event.MouseEvent);
                }
            }
            // The console writes a large paste in pieces: the next one is a moment away.
            if (keys.size() > 16) Sleep(10);
        }
        // A released key is no news: it must not put off the end of the waiting for a sequence.
        if (std::none_of(keys.begin(), keys.end(), [](const ConsoleKey& k) { return k.down || k.code == 0x12; })) {
            return false;
        }
        last = Clock::now();
        decoder.feed(keys);
        return true;
    }

    void take_mouse(const MOUSE_EVENT_RECORD& m) {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        GetConsoleScreenBufferInfo(out, &info);
        Event e = Event::of(Event::Type::mouse);
        e.mouse.x = std::max(0, m.dwMousePosition.X - info.srWindow.Left);
        e.mouse.y = std::max(0, m.dwMousePosition.Y - info.srWindow.Top);
        if (m.dwEventFlags & MOUSE_WHEELED) {
            e.mouse.button = static_cast<short>(HIWORD(m.dwButtonState)) > 0 ? 64 : 65;
            e.mouse.pressed = true;
        } else if (m.dwEventFlags & MOUSE_MOVED) {
            if (m.dwButtonState == 0) return;
            e.mouse.button = m.dwButtonState & 1 ? 0 : m.dwButtonState & 2 ? 2 : 1;
            e.mouse.pressed = e.mouse.moved = true;
        } else {
            const DWORD changed = m.dwButtonState ^ buttons;
            buttons = m.dwButtonState;
            if (changed == 0) return;
            e.mouse.button = changed & 1 ? 0 : changed & 2 ? 2 : 1;
            e.mouse.pressed = (m.dwButtonState & changed) != 0;
        }
        others.push_back(std::move(e));
    }

    bool wait(int timeout) {
        const HANDLE handles[] = {close_event, in};
        const DWORD r = WaitForMultipleObjects(2, handles, FALSE, timeout < 0 ? INFINITE : static_cast<DWORD>(timeout));
        if (r == WAIT_TIMEOUT) return false;
        if (r == WAIT_OBJECT_0 || r == WAIT_FAILED) {
            take_records();
            closed = true;
            return true;
        }
        return take_records();
    }

    std::optional<Event> ready() {
        if (auto e = decoder.next()) return e;
        if (!others.empty()) {
            Event e = std::move(others.front());
            others.erase(others.begin());
            return e;
        }
        if (closed) return Event::of(Event::Type::closed);
        if (new_size()) {
            resized = false;
            known = size();
            return Event::of(Event::Type::resize);
        }
        return std::nullopt;
    }
};

Terminal::Terminal() : impl_(std::make_unique<Impl>()) {
    if (!GetConsoleMode(impl_->in, &impl_->in_mode) || !GetConsoleMode(impl_->out, &impl_->out_mode)) {
        throw TerminalError("a terminal is required");
    }
    const DWORD out_mode = ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    if (!SetConsoleMode(impl_->out, out_mode)) throw TerminalError("Windows 10 version 1809 or newer is required");
    use_mouse(true);
    close_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    done_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(on_control, TRUE);
    write(terminal_start);
}

Terminal::~Terminal() {
    write(terminal_end);
    SetConsoleMode(impl_->in, impl_->in_mode);
    SetConsoleMode(impl_->out, impl_->out_mode);
    // The handler stays: if the window is being closed, it is waiting for this. The handles live as long as the
    // program.
    SetEvent(done_event);
}

void Terminal::use_mouse(bool on) {
    // With the mouse there is no quick edit: it takes the mouse and stops the program while something is selected.
    const DWORD mouse = on ? ENABLE_MOUSE_INPUT : ENABLE_QUICK_EDIT_MODE;
    SetConsoleMode(impl_->in, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS | mouse);
    write(on ? mouse_start : mouse_end);
}

std::pair<int, int> Terminal::size() const { return impl_->known = impl_->size(); }

void Terminal::write(std::string_view text) {
    if (text.empty()) return;
    // UTF-16, so that the code page of the console plays no part.
    const int size = static_cast<int>(text.size());
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), size, wide.data(), static_cast<int>(wide.size()));
    for (std::size_t i = 0; i < wide.size();) {
        std::size_t n = std::min<std::size_t>(wide.size() - i, 8000);
        if (i + n < wide.size() && IS_HIGH_SURROGATE(wide[i + n - 1])) --n;
        DWORD done = 0;
        if (!WriteConsoleW(impl_->out, wide.data() + i, static_cast<DWORD>(n), &done, nullptr) || done == 0) return;
        i += done;
    }
}

std::optional<Event> Terminal::read(int timeout) {
    const auto start = Clock::now();
    while (true) {
        if (auto e = impl_->ready()) return e;
        const int patience = impl_->decoder.patience();
        const int quiet = passed(impl_->last), waited = passed(start);
        if (patience >= 0 && quiet >= patience) {
            impl_->decoder.idle(quiet);
            continue;
        }
        if (timeout >= 0 && waited >= timeout) return std::nullopt;
        int pause = patience >= 0 ? patience - quiet : -1;
        if (timeout >= 0 && (pause < 0 || timeout - waited < pause)) pause = timeout - waited;
        impl_->wait(pause);
    }
}

bool Terminal::waiting() {
    impl_->wait(0);
    return impl_->decoder.waiting() || !impl_->others.empty() || impl_->closed || impl_->new_size();
}

}  // namespace dorli
