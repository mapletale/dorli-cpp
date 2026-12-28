#include <catch2/catch_test_macros.hpp>

#include "disk.h"
#include "json.h"

using namespace dorli;

namespace {

std::string sample(const char* name) { return read_file(path_of(DORLI_TEST_DATA) / "cards" / name); }

}  // namespace

TEST_CASE("a card of Dornix Library is written back byte for byte") {
    const std::string text = sample("plain.json");
    const auto card = parse_json(text);
    REQUIRE(card);
    CHECK(dump_json(*card) == text);
}

TEST_CASE("a file name that is not UTF-8 survives") {
    const auto card = parse_json(sample("surrogate.json"));
    REQUIRE(card);
    const std::string text = dump_json(*card);
    CHECK(text.find("/tmp/refbooks/\\udccf\\udcee\\udce2\\udce5\\udcf1\\udcf2\\udcfc.epub") != std::string::npos);
    CHECK(text.find("Комментарий «ёлочки» 🙂") != std::string::npos);
    const auto again = parse_json(text);
    REQUIRE(again);
    CHECK(*again == *card);
}

TEST_CASE("escapes") {
    const auto v = parse_json(R"({"a":"\ud83d\ude42 \\udcff \"\u0416\" \udc80x\ud800"})");
    REQUIRE(v);
    CHECK(dump_json(*v) == "{\n \"a\": \"🙂 \\\\udcff \\\"Ж\\\" \\udc80x\\ud800\"\n}");
}

TEST_CASE("what cannot be written back exactly is not taken") {
    CHECK_FALSE(parse_json(""));
    CHECK_FALSE(parse_json("{\"a\": 1"));
    CHECK_FALSE(parse_json("{\"a\": NaN}"));
    CHECK_FALSE(parse_json("{\"a\": \"\xD0\"}"));
    CHECK_FALSE(parse_json("{\"a\": 123456789012345678901234567890}"));
    CHECK_FALSE(parse_json("{\"a\": \"\U0010DCFF\"}"));
    CHECK_FALSE(parse_json(R"({"a": "\udbf7\udcff"})"));
    CHECK_FALSE(parse_json("{\"a\": \"\\"));
    CHECK(parse_json("{\"a\": 1798207490828613093, \"b\": 12.5, \"c\": -1}"));
}

TEST_CASE("values are what the parser of the library makes") {
    for (const char* text : {"5", "null", "\"a\"", "[]", "{}", "[[], {}, [[1]], {\"a\": {}}]", R"({"a": [1, -2, 3.5, true, false, null, "x"], "b": {"c": {"d": []}, "e": 1}})",
                             R"({"a": 1, "b": 2, "a": {"c": 3, "c": [4]}, "": 5, "b": 6, "a": 7})"}) {
        const auto made = parse_json(text);
        REQUIRE(made);
        CHECK(made->dump() == Json::parse(text).dump());
    }
    CHECK_FALSE(parse_json("[1, 1e999]"));
    CHECK_FALSE(parse_json("[1] 2"));
    CHECK_FALSE(parse_json("{\"a\": 1,}"));
}

TEST_CASE("an object may have a key for each book of a large library") {
    // Looking for each key among all the others would take minutes.
    Json object = Json::object();
    for (int n = 0; n < 200000; ++n) append_key(object, "a rather long name of a book " + std::to_string(n), n);
    std::string text = object.dump();
    text.back() = ',';
    text += "\"a rather long name of a book 7\": \"seven\"}";
    const auto again = parse_json(text);
    REQUIRE(again);
    CHECK(again->size() == 200000);
    CHECK((*again)["a rather long name of a book 7"] == "seven");
}
