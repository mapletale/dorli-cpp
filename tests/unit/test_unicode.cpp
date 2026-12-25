#include <catch2/catch_test_macros.hpp>
#include <random>

#include "unicode.h"

using namespace dorli;

namespace {

const std::string family = "\U0001F468\u200D\U0001F469\u200D\U0001F467";
const std::string thumb = "\U0001F44D\U0001F3FD";
const std::string flag = "\U0001F1F0\U0001F1FF";
const std::string short_i = "и\u0306";         // й in two code points

}  // namespace

TEST_CASE("a visible character is one step in both directions") {
    for (const std::string& c : {std::string("a"), std::string("Я"), short_i, std::string("е\u0308"), family, thumb, flag,
                                 std::string("漢"), std::string("e\u0301"), std::string("\u1112\u1161\u11AB")}) {
        const std::string text = "ю" + c + "ж";
        CAPTURE(c);
        CHECK(next_char(text, 2) == 2 + c.size());
        CHECK(prev_char(text, 2 + c.size()) == 2);
        for (std::size_t i = 2; i < 2 + c.size(); ++i) CHECK(char_start(text, i) == 2);
    }
    CHECK(prev_char(flag + flag, 16) == 8);
    CHECK(prev_char("", 0) == 0);
}

TEST_CASE("columns") {
    CHECK(text_width("Привет, мир") == 11);
    CHECK(text_width("Їжак ґанок әіңғүұқөһ") == 20);
    CHECK(text_width(short_i) == 1);
    CHECK(text_width("漢字") == 4);
    CHECK(text_width(family) == 2);
    CHECK(text_width(thumb) == 2);
    CHECK(text_width(flag) == 2);
    CHECK(text_width("\u2764\uFE0F") == 2);
    CHECK(text_width("\x01") == 2);
    CHECK(shown("\x1b") == "^[");
    CHECK(shown("\u200B") == "\u2666");
    CHECK(shown("\u202E") == "\u2666");
}

TEST_CASE("invalid bytes never break anything") {
    CHECK(valid_utf8("a\xD0") == "a\uFFFD");
    CHECK(valid_utf8("\xC0\xAF\xED\xA0\x80") == "\uFFFD\uFFFD\uFFFD\uFFFD\uFFFD");
    CHECK(valid_utf8("Ж\xFFж") == "Ж\uFFFDж");
    std::mt19937 random(1);
    for (int round = 0; round < 3000; ++round) {
        std::string text;
        for (int i = 0; i < 12; ++i) {
            const auto n = random() % 6;
            text += n == 0 ? "й" : n == 1 ? "\u0306" : n == 2 ? "\u200D" : n == 3 ? "\U0001F44D"
                                                                : std::string(1, static_cast<char>(random() % 256));
        }
        // Forward steps and backward steps stop at the same places.
        std::vector<std::size_t> there, back;
        for (std::size_t p = 0; p < text.size(); p = next_char(text, p)) there.push_back(p);
        for (std::size_t p = text.size(); p > 0;) back.insert(back.begin(), p = prev_char(text, p));
        REQUIRE(there == back);
        REQUIRE(valid_utf8(valid_utf8(text)) == valid_utf8(text));
    }
}

TEST_CASE("words") {
    const std::string text = "Ёлка, " + short_i + "од 42";
    CHECK(word_right(text, 0) == std::string("Ёлка, ").size());
    CHECK(word_left(text, text.size()) == text.size() - 2);
    CHECK(word_left(text, text.size() - 3) == std::string("Ёлка, ").size());
}

TEST_CASE("every key of the Russian layout has its Latin one") {
    const std::u32string russian = U"йцукенгшщзфывапролдячсмить", latin = U"qwertyuiopasdfghjklzxcvbnm";
    REQUIRE(russian.size() == latin.size());
    for (std::size_t i = 0; i < russian.size(); ++i) {
        CHECK(to_latin(russian[i]) == latin[i]);
        CHECK(to_latin(russian[i] - 32) == latin[i] - 32);
    }
    CHECK(to_latin(U'q') == U'q');
}
