// libFuzzer: everything that is not a book. Dictionaries, cards, .dlbook files, backups, answers of sites and of an AI,
// searches, keys and settings may hold anything: the program must not crash, hang or make a card that breaks its rules.
// The first byte tells what it is, the rest is the data.
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>

#include "ai.h"
#include "backup.h"
#include "compressed.h"
#include "dictionaries.h"
#include "dlbook.h"
#include "input.h"
#include "library.h"
#include "notes.h"
#include "settings.h"
#include "sources.h"
#include "text.h"
#include "unicode.h"
#include "wordforms.h"

using namespace dorli;

namespace {

void require(bool good, const char* what) {
    if (good) return;
    std::fprintf(stderr, "broken rule: %s\n", what);
    std::abort();
}

void text(const std::string& s) { require(valid_utf8(s) == s, "a text is UTF-8"); }

struct Page final : Net {
    std::string data;
    std::string get(const std::string&, const std::atomic<bool>&, std::size_t, const Progress&) const override { return data; }
};

const Path& workplace() {
    // Never destroyed: the folder is removed at the very end.
    static const Path* const folder = [] {
        const Path base = std::filesystem::is_directory("/dev/shm") ? Path("/dev/shm") : std::filesystem::temp_directory_path();
        const Path out = base / ("dorli-fuzz-" + std::to_string(getpid()));
        std::filesystem::remove_all(out);
        std::filesystem::create_directories(out);
        std::atexit([] {
            std::error_code e;
            std::filesystem::remove_all(workplace(), e);
        });
        return new Path(out);
    }();
    return *folder;
}

const Json& a_card() {
    static const Json card = *parse_json(R"({"format": 1, "id": "00000000000000000000000000000001", "added": "2026-01-01T00:00:00Z", "opened": "",
        "meta": {"title": "Solaris", "authors": ["Lem"], "sort": ["Lem"], "series": "", "number": "", "year": "", "lang": "en", "publisher": "", "isbn": "",
        "genres": [], "annotation": ""}, "edits": {}, "status": "new", "rating": 0, "tags": ["sea"], "note": "", "files": [{"sha256":
        "0000000000000000000000000000000000000000000000000000000000000001", "size": 1, "type": "fb2", "drm": false, "locations": []}],
        "position": null, "bookmarks": [], "highlights": [], "corrections": []})");
    return card;
}

// A card that the program has taken: every place that shows it must do with it.
void check_card(Json card) {
    mend(card);
    require(is_card(card), "a mended card is a card");
    Json again = card;
    require(!mend(again), "nothing is left to mend");
    for (const char* field : {"title", "series", "number", "year", "lang", "publisher", "isbn", "annotation", "note", "status"}) card_text(card, field);
    for (const char* field : {"authors", "genres", "tags"}) card_list(card, field);
    for (const char* field : {"title", "authors", "series", "year", "format", "rating", "tags", "ai", "status"}) links(card, field);
    percent_read(card);
    locations_of(card);
    const Json a = assessment_of(card);
    opinion_text(a);
    opinion_lines(a, 40);
    require(parse_json(dump_json(card)) == std::optional(card), "a card is read as it was written");
}

void dictionary(const std::string& data) {
    static constexpr const char* names[] = {"a.zip", "a.tar", "a.dsl", "eng-rus.tar.xz"};
    static Disk disk;
    const Path folder = workplace() / "dictionaries";
    try {
        const std::string name = names[data.empty() ? 0 : static_cast<unsigned char>(data[0]) % std::size(names)];
        const Dictionary d = add_dictionary(disk, folder, name, data.substr(std::min<std::size_t>(1, data.size())));
        require(d.words > 0, "a dictionary has words");
        for (const char* word : {"cat", "went", "к", ""}) {
            for (const Article& a : d.look_up(word)) {
                text(a.word);
                text(a.text);
            }
            for (const std::string& w : d.similar(word)) text(w);
        }
    } catch (const DictError&) {
    }
    for (const Path& p : list_files(folder)) {
        require(p.extension() == ".sqlite", "nothing unfinished stays");
        std::filesystem::remove(folder / p);
    }
}

void backup(const std::string& data) {
    static Disk disk;
    const Path file = workplace() / "a.zip", home = workplace() / "library";
    std::filesystem::remove_all(home);
    write_atomic(disk, file, data, false);
    try {
        Library library(disk, home);
        OtherLibrary other(file, library);
        import_cards(library, other, {}, workplace() / "books");
        require(library.broken().empty(), "the library is whole");
        for (const auto& row : library.rows()) check_card(*library.get(row.first));
    } catch (const LibraryError&) {
    }
    std::filesystem::remove_all(workplace() / "books");
}

void answer_of_a_site(const std::string& data) {
    Page page;
    page.data = data;
    std::vector<const Source*> all;
    for (const Source& s : sources()) all.push_back(&s);
    const auto wait = [](const Search& search) {
        while (!search.done()) usleep(20);
        for (const Facts& f : search.results()) {
            for (const std::string* s : {&f.title, &f.series, &f.number, &f.year, &f.lang, &f.publisher, &f.isbn, &f.annotation}) text(*s);
            for (const auto* list : {&f.authors, &f.tags}) {
                for (const std::string& s : *list) text(s);
            }
            require(!f.title.empty(), "a book has a title");
        }
        return search.results();
    };
    const Search search(page, all, {"Solaris", "Lem", "", "1961"}, "key");
    for (const Facts& f : wait(search)) {
        const Search more(page, f);
        wait(more);
    }
    const std::atomic<bool> stop = false;
    try {
        for (const FreeDictionary& d : free_dictionaries(page, stop)) text(d.id);
    } catch (const NetError&) {
    }
}

void keys(const std::string& data) {
    // In whatever pieces the bytes come, the events are the same.
    const auto read = [&](std::size_t piece) {
        InputDecoder decoder;
        std::vector<std::string> out;
        const auto take = [&] {
            while (const auto e = decoder.next()) out.push_back(std::to_string(static_cast<int>(e->type)) + e->text);
        };
        for (std::size_t i = 0; i < data.size(); i += piece) {
            decoder.feed(std::string_view(data).substr(i, piece));
            take();
        }
        decoder.idle(100000);
        take();
        return out;
    };
    const auto whole = read(data.size() + 1);
    require(whole == read(1), "the events do not depend on the pieces");
    for (const std::string& e : whole) text(e);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size) {
    if (size == 0) return 0;
    const std::string data(reinterpret_cast<const char*>(bytes) + 1, size - 1);
    const std::string good = valid_utf8(data);
    switch (bytes[0] % 11) {
        case 0: dictionary(data); break;
        case 1: backup(data); break;
        case 2:
            try {
                Zip zip(data);
                dlbook_book(zip);
                const Json theirs = dlbook_card(zip);
                for (const bool fresh : {true, false}) {
                    Json card = a_card();
                    join_dlbook(card, theirs, fresh);
                    require(is_card(card), "a joined card is a card");
                    check_card(card);
                }
            } catch (const BookError&) {
            } catch (const ZipError&) {
            }
            break;
        case 3:
            looks_like_answer(good);
            try {
                for (const Json& raw : ai_answers(good).books) {
                    Json card = a_card();
                    card["assessment"] = new_assessment(raw);
                    ai_offers(card, card["assessment"]);
                    answer_is_about(raw, card);
                    text(answer_name(raw));
                    check_card(card);
                }
            } catch (const NoAnswer&) {
            }
            break;
        case 4:
            if (auto card = parse_json(data)) {
                require(card->dump() == Json::parse(data, nullptr, false).dump() || data.find("\\u") != data.npos, "JSON is read right");
                if (is_card(*card)) check_card(*card);
            }
            break;
        case 5: {
            Row row;
            row.title = "Солярис";
            row.search = fold("Солярис Лем solaris.fb2");
            row.year = "1961";
            const RowTest test = compile_query(good);
            if (!test) break;               // nothing is asked for
            const bool found = test(row);
            require(found == compile_query(good)(row), "a search gives the same twice");
            break;
        }
        case 6: answer_of_a_site(data); break;
        case 7: keys(data); break;
        case 8: {
            static Disk disk;
            const Path file = workplace() / "settings.json";
            write_atomic(disk, file, data, false);
            Settings s = Settings::load(file);
            require(s.save(disk, file), "settings are saved");
            const std::string once = read_file(file);
            Settings::load(file).save(disk, file);
            require(read_file(file) == once, "settings do not change by themselves");
            break;
        }
        case 9:
            text(plain_article(from_utf8(good), U"mhxg"[good.size() % 4]));
            for (const char* lang : {"en", "ru", "fr", ""}) base_forms(word_key(from_utf8(good)), lang);
            break;
        default:
            try {
                const std::string out = decompressed(data, 1 << 20);
                for (const TarFile& f : tar_files(out)) require(f.data.data() >= out.data() && f.data.data() + f.data.size() <= out.data() + out.size(), "a file is inside");
            } catch (const CompressedError&) {
            }
    }
    return 0;
}
