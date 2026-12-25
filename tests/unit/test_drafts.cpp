#include <catch2/catch_test_macros.hpp>

#include "drafts.h"
#include "temporary.h"

using namespace dorli;
using namespace std::chrono_literals;

TEST_CASE("a draft is on the disk a second after the first change") {
    const Temporary t;
    Disk disk;
    Draft draft(disk, t.path / "drafts", {{"book", "x"}});
    const Draft::Clock::time_point start{};
    CHECK(draft.patience(start) == -1);
    std::string text;
    for (int i = 0; i < 9; ++i) {           // typing without a pause does not put it off
        text += "ж";
        draft.change(text, start + i * 110ms);
        draft.tick(start + i * 110ms);
    }
    CHECK(saved_drafts(t.path / "drafts").empty());
    CHECK(draft.patience(start + 900ms) == 100);
    draft.tick(start + 1000ms);
    const auto found = saved_drafts(t.path / "drafts");
    REQUIRE(found.size() == 1);
    CHECK(found[0].text == text);
    CHECK(found[0].place == Json{{"book", "x"}});
    CHECK(draft.patience(start + 1000ms) == -1);
    draft.discard();
    CHECK(saved_drafts(t.path / "drafts").empty());
}

TEST_CASE("a new draft never writes over an old one") {
    const Temporary t;
    Disk disk;
    for (const char* text : {"один", "два"}) {
        Draft draft(disk, t.path, {{"book", "x"}});
        draft.change(text);
        CHECK(draft.flush());
    }
    const auto found = saved_drafts(t.path);
    REQUIRE(found.size() == 2);
    Draft draft(disk, t.path, found[0].place);
    draft.adopt(found[0]);
    draft.change("один и ещё");
    draft.flush();
    CHECK(saved_drafts(t.path).size() == 2);
    CHECK(saved_drafts(t.path)[0].text == "один и ещё");
    draft.discard();
    CHECK(saved_drafts(t.path).size() == 1);
}

TEST_CASE("a disk that does not take the draft is tried again") {
    const Temporary t;
    Disk disk;
    write_atomic(disk, t.path / "file", "");
    Draft draft(disk, t.path / "file" / "drafts", {{"book", "x"}});     // a folder inside a file cannot be
    const Draft::Clock::time_point start{};
    draft.change("текст", start);
    draft.tick(start + 1s);
    CHECK_FALSE(draft.problem().empty());
    CHECK(draft.patience(start + 1s) == 1000);
    disk.remove(t.path / "file");
    draft.tick(start + 2s);
    CHECK(draft.problem().empty());
    CHECK(saved_drafts(t.path / "file" / "drafts").size() == 1);
}

TEST_CASE("strange files among the drafts do no harm") {
    const Temporary t;
    Disk disk;
    write_atomic(disk, t.path / "a.json", "{");
    write_atomic(disk, t.path / "b.json", "[1]");
    write_atomic(disk, t.path / "c.json", R"({"place": {}, "text": 5})");
    write_atomic(disk, t.path / "d.txt", "x");
    CHECK(saved_drafts(t.path).empty());
}
