#include <catch2/catch_test_macros.hpp>

#include "screen.h"

using namespace dorli;

TEST_CASE("text is cut by whole characters") {
    Screen s(6, 2);
    CHECK(s.put(0, 0, "Привет, мир") == 6);
    CHECK(s.row(0) == "Привет");
    CHECK(s.put(0, 1, "漢字漢", {}, 5) == 4);
    CHECK(s.row(1) == "漢字  ");
}

TEST_CASE("half of a wide character never stays") {
    Screen s(6, 1);
    s.put(0, 0, "漢字漢");
    s.put(1, 0, "я");
    CHECK(s.row(0) == " я字漢");
    s.put(4, 0, "ж");
    CHECK(s.row(0) == " я字ж ");
}

TEST_CASE("control characters do not reach the terminal") {
    Screen s(12, 1);
    s.put(0, 0, "a\x1b[2J\tb");
    CHECK(s.row(0) == "a^[[2J    b ");
}

TEST_CASE("only changes are sent") {
    Screen s(20, 2);
    s.put(0, 0, "Привет");
    CHECK(s.update().find("Привет") != std::string::npos);
    CHECK(s.update() == "\x1b[?25l");
    s.put(1, 0, "л");
    const std::string out = s.update();
    CHECK(out.find("\x1b[1;2H") != std::string::npos);
    CHECK(out.find("л") != std::string::npos);
    CHECK(out.find("вет") == std::string::npos);
}

TEST_CASE("nothing outside of the window is touched") {
    Screen s(4, 2);
    s.put(-2, 0, "абвгдежз");
    s.put(0, 5, "нет");
    s.fill(-3, 1, 100, {}, "x");
    s.frame(-1, -1, 10, 10, "заголовок");
    CHECK(s.row(0).size() > 0);
    s.resize(1, 1);
    s.put(0, 0, "漢");
    CHECK(s.row(0) == " ");
}
