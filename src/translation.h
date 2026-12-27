// The languages of the interface. The texts in the program are English; the tables are in translations.inc.
#pragma once

#include <concepts>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dorli {

// The codes and the names of the languages, in the languages themselves.
const std::vector<std::pair<std::string, std::string>>& languages();
// "en", "ru" or "fr"; anything else is English.
void set_language(std::string_view code);
std::string interface_language();
// The language of the system, "ru", or an empty text.
std::string system_language();

// The text in the language of the interface. tests/test_translations.py looks for every tr("...") in the sources, so
// the argument has to be a literal; texts that are kept in tables are marked with to_translate().
std::string tr(std::string_view text);
constexpr const char* to_translate(const char* text) { return text; }

struct Filling {
    std::string text;
    Filling(std::string s) : text(std::move(s)) {}
    Filling(const char* s) : text(s) {}
    template <std::integral T>
    Filling(T n) : text(std::to_string(n)) {}
};
// Puts the values in the places of %s and %d, one after another; %% is a percent sign.
std::string filled(std::string_view pattern, std::initializer_list<Filling> values);

}  // namespace dorli
