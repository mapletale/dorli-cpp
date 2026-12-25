#include <windows.h>
#include <shellapi.h>

#include <cstring>
#include <string>

#include "desktop.h"

namespace dorli {

namespace {

struct Clipboard {
    bool open = false;
    Clipboard() {
        // Another program may be using it at this moment.
        for (int i = 0; i < 5 && !open; ++i) {
            open = OpenClipboard(nullptr) != 0;
            if (!open) Sleep(20);
        }
    }
    ~Clipboard() {
        if (open) CloseClipboard();
    }
    Clipboard(const Clipboard&) = delete;
    Clipboard& operator=(const Clipboard&) = delete;
};

}  // namespace

bool SystemDesktop::open(const Path& file) {
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", full_path(file).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return result > 32;
}

bool SystemDesktop::copy(const std::string& text) {
    std::string lines;
    for (const char c : text) lines += c == '\n' ? std::string("\r\n") : std::string(1, c);
    const int size = static_cast<int>(lines.size());
    const int wide = MultiByteToWideChar(CP_UTF8, 0, lines.data(), size, nullptr, 0);
    const Clipboard clipboard;
    if (!clipboard.open || !EmptyClipboard()) return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<SIZE_T>(wide) + 1) * sizeof(wchar_t));
    auto* out = memory ? static_cast<wchar_t*>(GlobalLock(memory)) : nullptr;
    if (!out) return false;
    MultiByteToWideChar(CP_UTF8, 0, lines.data(), size, out, wide);
    out[wide] = L'\0';
    GlobalUnlock(memory);
    if (SetClipboardData(CF_UNICODETEXT, memory)) return true;      // the memory belongs to the system now
    GlobalFree(memory);
    return false;
}

std::optional<std::string> SystemDesktop::paste() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return std::nullopt;
    const Clipboard clipboard;
    HGLOBAL memory = clipboard.open ? GetClipboardData(CF_UNICODETEXT) : nullptr;
    const auto* text = memory ? static_cast<const wchar_t*>(GlobalLock(memory)) : nullptr;
    if (!text) return std::nullopt;
    const std::size_t room = GlobalSize(memory) / sizeof(wchar_t);
    const int length = static_cast<int>(wcsnlen(text, room));
    std::string out(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    GlobalUnlock(memory);
    return out;
}

}  // namespace dorli
