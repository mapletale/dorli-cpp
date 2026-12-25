#include <catch2/catch_test_macros.hpp>
#include <functional>

#include "cards.h"
#include "drafts.h"
#include "temporary.h"

using namespace dorli;

namespace {

struct Killed {};       // not an error of the disk: nothing in the program may catch it

// Counts the steps that change the disk. At the step number stop the program ends, or the disk fails.
class FaultyDisk : public Disk {
public:
    enum class Fault { none, killed, error_once, full };
    int steps = 0, stop = 0;
    Fault fault = Fault::none;

    void write(const Path& p, std::string_view data, bool durable) override {
        step(p, true, [&] { Disk::write(p, data.substr(0, data.size() / 2), false); });
        Disk::write(p, data, durable);
    }
    void replace(const Path& a, const Path& b) override {
        step(b);
        Disk::replace(a, b);
    }
    void remove(const Path& p) override {
        step(p);
        Disk::remove(p);
    }
    void make_dirs(const Path& p) override {
        step(p);
        Disk::make_dirs(p);
    }
    void link(const Path& a, const Path& b) override {
        step(b);
        Disk::link(a, b);
    }

private:
    void step(const Path& p, bool needs_room = false, const std::function<void()>& halfway = {}) {
        ++steps;
        if (fault == Fault::none || steps < stop) return;
        if (fault == Fault::killed) {
            if (steps == stop && halfway) halfway();
            throw Killed{};
        }
        if (steps == stop || (fault == Fault::full && needs_room)) {
            if (halfway) halfway();
            throw DiskError(std::make_error_code(std::errc::no_space_on_device), p);
        }
    }
};

Json sample() { return *parse_json(read_file(path_of(DORLI_TEST_DATA) / "cards" / "plain.json")); }
const std::string id = "16eac36030f8263f16b3938eb49b3f29";

std::string note_of(const Path& root) {
    Disk disk;
    const Cards cards(disk, root);
    const auto card = cards.get(id);
    REQUIRE(card);
    return card->data["note"];
}

void put(const Path& file, const std::string& text) {
    Disk disk;
    write_atomic(disk, file, text);
}

}  // namespace

TEST_CASE("cards are saved and read") {
    const Temporary t;
    Disk disk;
    Cards cards(disk, t.path);
    CHECK(cards.ids().empty());
    Card card{sample()};
    cards.save(card);
    CHECK(cards.ids() == std::vector<std::string>{id});
    CHECK(read_file(t.path / "books" / (id + ".json")) == dump_json(sample()));
    const auto read = cards.get(id);
    REQUIRE(read);
    CHECK_FALSE(read->mended);
    CHECK(read->data == sample());
    CHECK_FALSE(cards.get("../library"));
    CHECK_FALSE(cards.get("no such card"));
}

TEST_CASE("unknown fields stay") {
    const Temporary t;
    Disk disk;
    Cards cards(disk, t.path);
    Card card{sample()};
    card.data["from the future"] = {{"a", 1}};
    card.data["highlights"][0]["shape"] = "круг";
    cards.save(card);
    CHECK(cards.get(id)->data == card.data);
}

TEST_CASE("the program is stopped, or the disk fails, at every step of saving") {
    using Fault = FaultyDisk::Fault;
    int total = 0;
    for (const Fault fault : {Fault::killed, Fault::error_once, Fault::full}) {
        for (int stop = 1;; ++stop) {
            const Temporary t;
            {
                Disk disk;
                Cards cards(disk, t.path);
                Card card{sample()};
                for (const char* note : {"первая", "старая"}) {
                    card.data["note"] = note;
                    cards.save(card);
                }
            }
            bool saved = false, stopped = false;
            {
                FaultyDisk disk;
                Cards cards(disk, t.path);
                auto card = cards.get(id);
                Draft draft(disk, cards.drafts_dir(), {{"book", id}, {"field", "note"}});
                disk.steps = 0;
                disk.stop = stop;
                disk.fault = fault;
                const std::string text = "новая заметка";
                try {
                    draft.change(text);
                    const bool drafted = draft.flush();
                    card->data["note"] = text;
                    cards.save(*card);
                    saved = true;
                    draft.discard();
                    stopped = !drafted;
                } catch (const Killed&) {
                    stopped = true;
                } catch (const DiskError&) {
                    stopped = true;
                    // The program goes on: with room on the disk again the same card is saved.
                    disk.fault = Fault::none;
                    if (!saved) cards.save(*card);
                    saved = true;
                }
            }
            CAPTURE(static_cast<int>(fault), stop);
            const std::string now = note_of(t.path);
            CHECK((now == "новая заметка" || (now == "старая" && !saved)));
            // Opening the library cleans up, and every other file can be read.
            for (const char* folder : {"books", "previous", "drafts"}) {
                for (const Path& name : list_files(t.path / folder)) {
                    CHECK_FALSE(is_leftover(name));
                    CHECK(parse_json(read_file(t.path / folder / name)));
                }
            }
            if (!stopped) break;
            ++total;
        }
    }
    CHECK(total > 25);
}

TEST_CASE("a new library is stopped at every step") {
    for (int stop = 1;; ++stop) {
        const Temporary t;
        FaultyDisk disk;
        disk.fault = FaultyDisk::Fault::killed;
        disk.stop = stop;
        bool done = false;
        try {
            const Cards cards(disk, t.path / "новая");
            done = true;
        } catch (const Killed&) {
        }
        Disk real;
        CHECK(Cards(real, t.path / "новая").library()["format"] == card_format);
        if (done) break;
    }
}

TEST_CASE("a card that a power failure has spoiled comes back from the previous one") {
    const Temporary t;
    Disk disk;
    Cards cards(disk, t.path);
    Card card{sample()};
    cards.save(card);
    card.data["note"] = "последняя";
    cards.save(card);
    const Path file = t.path / "books" / (id + ".json");
    for (const std::string& spoiled : {std::string(), std::string("{\"id\": \"16"), std::string(500, '\0')}) {
        put(file, spoiled);
        auto back = cards.get(id);
        REQUIRE(back);
        CHECK(back->recovered);
        CHECK(back->data == sample());
    }
    auto back = cards.get(id);
    cards.save(*back);
    CHECK_FALSE(cards.get(id)->recovered);
    CHECK(read_file(t.path / "damaged" / (id + ".json")) == std::string(500, '\0'));
}

TEST_CASE("wrong values are put right, and the file is kept as it was") {
    const Temporary t;
    Disk disk;
    Cards cards(disk, t.path);
    Json strange = sample();
    strange["tags"] = "школа";
    strange["rating"] = 99;
    strange["note"] = nullptr;
    strange["meta"]["year"] = 1978;
    strange["meta"]["authors"] = {"Пушкин", 5};
    strange["edits"]["title"] = nullptr;
    strange["highlights"].push_back({{"id", "x"}, {"comment", "без места"}, {"parts", Json::array()}});
    const std::string before = dump_json(strange);
    put(t.path / "books" / (id + ".json"), before);
    auto card = cards.get(id);
    REQUIRE(card);
    CHECK(card->mended);
    CHECK(card->data["tags"] == Json::array({"школа"}));
    CHECK(card->data["rating"] == 5);
    CHECK(card->data["note"] == "");
    CHECK(card->data["meta"]["year"] == "1978");
    CHECK(card->data["meta"]["authors"] == Json::array({"Пушкин"}));
    CHECK_FALSE(card->data["edits"].contains("title"));
    CHECK(card->data["highlights"].size() == 1);
    cards.save(*card);
    CHECK(read_file(t.path / "damaged" / (id + ".json")) == before);
    CHECK_FALSE(cards.get(id)->mended);
}

TEST_CASE("what a newer program has written is not touched") {
    const Temporary t;
    Disk disk;
    {
        Cards cards(disk, t.path);
        Card card{sample()};
        cards.save(card);
        cards.save(card);
        put(t.path / "books" / (id + ".json"), R"({"format": 2, "id": "16eac36030f8263f16b3938eb49b3f29"})");
        CHECK_FALSE(cards.get(id));
    }
    for (const char* text : {R"({"format": 2, "folders": []})", "{", ""}) {
        put(t.path / "library.json", text);
        CHECK_THROWS_AS(Cards(disk, t.path), LibraryError);
        CHECK(read_file(t.path / "library.json") == text);
    }
}

TEST_CASE("a library is open in one window only") {
    const Temporary t;
    Disk disk;
    {
        const Cards first(disk, t.path);
        CHECK_THROWS_AS(Cards(disk, t.path), LibraryError);
    }
    CHECK_NOTHROW(Cards(disk, t.path));
}
