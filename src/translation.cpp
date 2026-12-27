#include "translation.h"

#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#endif

#include "disk.h"

namespace dorli {

namespace {

struct Translation {
    const char *english, *russian, *french;
};
constexpr Translation table[] = {
#include "translations.inc"
};

int current = 0;        // the number of the language in languages()

}  // namespace

const std::vector<std::pair<std::string, std::string>>& languages() {
    static const std::vector<std::pair<std::string, std::string>> all = {
        {"en", "English"}, {"ru", "Русский"}, {"fr", "Français"}};
    return all;
}

void set_language(std::string_view code) {
    current = 0;
    for (std::size_t i = 0; i < languages().size(); ++i) {
        if (languages()[i].first == code) current = static_cast<int>(i);
    }
}

std::string interface_language() { return languages()[static_cast<std::size_t>(current)].first; }

std::string system_language() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) < 3) return "";
    const std::string locale = {static_cast<char>(name[0]), static_cast<char>(name[1])};
#else
    std::string locale;
    for (const char* variable : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        if (locale.empty()) locale = environment(variable).string();
    }
#endif
    return locale.size() < 2 || locale.starts_with("C.") ? "" : locale.substr(0, 2);
}

std::string tr(std::string_view text) {
    if (current == 0) return std::string(text);
    static const auto index = [] {
        std::unordered_map<std::string_view, const Translation*> out;
        for (const Translation& t : table) out[t.english] = &t;
        return out;
    }();
    const auto i = index.find(text);
    if (i == index.end()) return std::string(text);
    return current == 1 ? i->second->russian : i->second->french;
}

std::string filled(std::string_view pattern, std::initializer_list<Filling> values) {
    std::string out;
    const auto* value = values.begin();
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char next = pattern[i] == '%' && i + 1 < pattern.size() ? pattern[i + 1] : '\0';
        if (next == '%') {
            out += '%';
            ++i;
        } else if ((next == 's' || next == 'd') && value != values.end()) {
            out += (value++)->text;
            ++i;
        } else {
            out += pattern[i];
        }
    }
    return out;
}

}  // namespace dorli
