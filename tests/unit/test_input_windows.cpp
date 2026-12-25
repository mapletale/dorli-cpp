#include <catch2/catch_test_macros.hpp>

#include "input_windows.h"

using namespace dorli;

namespace {

constexpr std::uint32_t right_alt = 1, left_alt = 2, left_ctrl = 8, shift = 0x10;

std::vector<ConsoleKey> typed(std::u16string_view text) {
    std::vector<ConsoleKey> out;
    for (const char16_t c : text) {
        const std::uint16_t code = c == u'\r' ? 0x0D : c == 0x1b ? 0x1B : 0;
        out.push_back({true, 1, code, c, 0});
        out.push_back({false, 1, code, c, 0});
    }
    return out;
}

std::vector<std::string> names(ConsoleDecoder& d) {
    std::vector<std::string> out;
    while (const auto e = d.next()) out.push_back((e->type == Event::Type::paste ? "Paste:" : "") + e->text);
    return out;
}

std::vector<std::string> read(const std::vector<ConsoleKey>& keys) {
    ConsoleDecoder d;
    d.feed(keys);
    d.idle(InputDecoder::escape_ms);
    return names(d);
}

using Names = std::vector<std::string>;

}  // namespace

TEST_CASE("Windows: letters and characters of two halves") {
    CHECK(read(typed(u"Щёґ漢")) == Names{"Щ", "ё", "ґ", "漢"});
    CHECK(read(typed(u"🙂")) == Names{"🙂"});
    ConsoleDecoder d;                           // the halves can come at different times
    d.feed({{true, 1, 0, 0xD83D, 0}});
    CHECK(names(d).empty());
    d.feed({{true, 1, 0, 0xDE42, 0}});
    CHECK(names(d) == Names{"🙂"});
}

TEST_CASE("Windows: keys do not depend on the layout") {
    CHECK(read({{true, 1, 'S', 0x13, left_ctrl}}) == Names{"C-s"});
    CHECK(read({{true, 1, 'S', 0, left_ctrl}}) == Names{"C-s"});
    CHECK(read({{true, 1, 'X', u'ч', left_alt}}) == Names{"M-x"});
    CHECK(read({{true, 1, 'X', u'Ч', left_alt | shift}}) == Names{"M-S-x"});
    CHECK(read({{true, 1, 0x25, 0, left_ctrl | shift}}) == Names{"C-S-Left"});
    CHECK(read({{true, 1, 0x71, 0, 0}, {true, 1, 0x0D, u'\r', 0}, {true, 1, 0x08, 8, 0}}) ==
          Names{"F2", "Enter", "Backspace"});
    CHECK(read({{true, 1, 0x1B, 0x1b, 0}}) == Names{"Esc"});
}

TEST_CASE("Windows: AltGr and characters entered by number") {
    CHECK(read({{true, 1, 'E', u'€', right_alt | left_ctrl}}) == Names{"€"});
    CHECK(read({{false, 1, 0x12, u'Ж', 0}}) == Names{"Ж"});
    CHECK(read({{true, 3, 0, u'ы', 0}}) == Names{"ы", "ы", "ы"});
}

TEST_CASE("Windows: a paste with the marks of the terminal") {
    CHECK(read(typed(u"\x1b[200~один\rдва\x1b[201~ж")) == Names{"Paste:один\nдва", "ж"});
    ConsoleDecoder d;
    d.feed(typed(u"\x1b[200~один, два, три, четыре, пять\r"));
    d.feed(typed(u"шесть\x1b[201~"));
    CHECK(names(d) == Names{"Paste:один, два, три, четыре, пять\nшесть"});
}

TEST_CASE("Windows: a paste without marks") {
    CHECK(read(typed(u"первая\r\nвторая")) == Names{"Paste:первая\nвторая"});
    CHECK(read({typed(u"да\r")}) == Names{"д", "а", "Enter"});
    // a line feed inside a paste comes as Ctrl+Enter
    auto keys = typed(u"первая");
    keys.push_back({true, 1, 0x0D, u'\n', left_ctrl});
    for (const auto& k : typed(u"вторая")) keys.push_back(k);
    CHECK(read(keys) == Names{"Paste:первая\nвторая"});
}
