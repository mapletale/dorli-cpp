#include <catch2/catch_test_macros.hpp>

#include "compressed.h"
#include "dictionaries.h"
#include "faulty_disk.h"
#include "program.h"
#include "sha512.h"
#include "wordforms.h"

namespace {

std::string number(std::size_t n, int bytes = 4) {
    std::string out;
    for (int i = bytes - 1; i >= 0; --i) out += static_cast<char>(n >> (8 * i) & 255);
    return out;
}

using Entries = std::vector<std::pair<std::string, std::string>>;
const Entries entries = {{"book", "книга"}, {"go", "идти, ехать"}, {"mouse", "мышь"}, {"run", "бежать"}};

// StarDict: the files by their endings.
std::map<std::string, std::string> stardict(const Entries& all, const std::string& name = "English - Russian") {
    std::string index, data;
    for (const auto& [word, text] : all) {
        index += word + '\0' + number(data.size()) + number(text.size());
        data += text;
    }
    return {{".ifo", "StarDict's dict ifo file\nversion=2.4.2\nbookname=" + name + "\nsametypesequence=m\n"}, {".idx", index}, {".dict", data}};
}

std::string tar(const std::map<std::string, std::string>& files, const std::string& stem) {
    std::string out;
    for (const auto& [end, data] : files) {
        std::string head(512, '\0');
        const std::string name = stem + end;
        name.copy(head.data(), 99);
        char size[13];
        std::snprintf(size, sizeof size, "%011o", static_cast<unsigned>(data.size()));
        head.replace(124, 11, size, 11);
        head[156] = '0';
        head.replace(148, 8, "        ");
        unsigned sum = 0;
        for (const char c : head) sum += static_cast<unsigned char>(c);
        std::snprintf(size, sizeof size, "%06o", sum);
        head.replace(148, 6, size, 6);
        head[154] = '\0';
        out += head + data + std::string((512 - data.size() % 512) % 512, '\0');
    }
    return out + std::string(1024, '\0');
}

struct Workplace : Temporary {
    Disk disk;
    Path home = path / "dictionaries";
    Path save(const std::map<std::string, std::string>& files, const std::string& stem = "eng-rus") {
        for (const auto& [end, data] : files) put(path / path_of(stem + end), data);
        return path / path_of(stem + files.begin()->first);
    }
};

}  // namespace

TEST_CASE("a dictionary of StarDict is added, found by forms of words, and replaced by a newer one") {
    Workplace f;
    f.save(stardict(entries));
    const Dictionary d = add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo");
    CHECK(d.name == "English - Russian");
    CHECK(d.source == "en");
    CHECK(d.target == "ru");
    CHECK(d.words == 4);
    CHECK(d.look_up("Mice") == std::vector<Article>{{"mouse", "мышь"}});
    CHECK(d.look_up("went") == std::vector<Article>{{"go", "идти, ехать"}});
    CHECK(d.look_up("nothing").empty());
    CHECK(d.similar("bok") == std::vector<std::string>{"book"});
    f.save(stardict({{"new", "новый"}}));
    add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo");
    CHECK(dictionaries_in(f.home).good.size() == 1);
    // Another dictionary with the same name of the file does not take its place.
    f.save(stardict(entries, "Another"));
    add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo");
    CHECK(dictionaries_in(f.home).good.size() == 2);
}

TEST_CASE("the names of the files of a dictionary may differ in the case of letters") {
    Workplace f;
    auto files = stardict(entries);
    files[".IDX"] = files[".idx"];
    files.erase(".idx");
    f.save(files);
    CHECK(add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo").words == 4);
}

TEST_CASE("damaged and stopped dictionaries leave nothing behind") {
    Workplace f;
    const std::map<std::string, std::string> bad = {{"a.ifo", ""}, {"b.ifo", "hello"}, {"c.dsl", "hello"}, {"d.index", "a\t!\t?"}, {"e.zip", "PK"},
                                                    {"f.tar.xz", "xx"}, {"g.tar.gz", "\x1f\x8b\x08"}, {"h.tar.bz2", "BZh9"}, {"i.txt", "x"},
                                                    {"j.ifo", "StarDict's dict ifo file\nbookname=x\n"}, {"k.tar", tar({{".txt", "x"}}, "x")}};
    for (const auto& [name, data] : bad) {
        INFO(name);
        put(f.path / name, data);
        CHECK_THROWS_AS(add_dictionary(f.disk, f.home, f.path / name), DictError);
    }
    f.save(stardict(entries));
    CHECK_THROWS_AS(add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo", [](std::size_t, std::size_t) { return false; }), Stopped);
    CHECK(list_files(f.home).empty());
    // A dictionary that was damaged later is told about.
    put(f.home / "x.sqlite", "hello");
    const Dictionaries all = dictionaries_in(f.home);
    CHECK(all.good.empty());
    CHECK(all.bad.size() == 1);
}

TEST_CASE("an archive cut at any place is refused") {
    const std::string whole = tar(stardict(entries), "../../eng-rus");
    Workplace f;
    CHECK(add_dictionary(f.disk, f.home, "x.tar", whole).words == 4);
    CHECK_FALSE(file_exists(f.path.parent_path() / "eng-rus.ifo"));      // a name that leads out is only a name
    for (std::size_t cut = 0; cut < whole.size(); cut += 97) {
        try {
            add_dictionary(f.disk, f.home, "x.tar", whole.substr(0, cut));
        } catch (const DictError&) {
        }
    }
    CHECK(tar_files(whole).size() == 3);
}

TEST_CASE("a full disk while a dictionary is added") {
    Workplace f;
    f.save(stardict(entries));
    add_dictionary(f.disk, f.home, f.path / "eng-rus.ifo");
    for (int step = 1;; ++step) {
        FaultyDisk broken;
        broken.stop = step;
        broken.fault = FaultyDisk::Fault::full;
        try {
            add_dictionary(broken, f.home, f.path / "eng-rus.ifo");
            break;
        } catch (const DiskError&) {
        }
        CHECK(dictionaries_in(f.home).good.size() == 1);
        CHECK(dictionaries_in(f.home).bad.empty());
        REQUIRE(step < 20);
    }
}

TEST_CASE("SHA-512") {
    CHECK(sha512("abc") == "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    CHECK(sha512("").starts_with("cf83e1357eefb8bd"));
    CHECK(sha512(std::string(111, 'a')).starts_with("fa9121c7b32b9e01"));
    CHECK(sha512(std::string(112, 'a')).starts_with("c01d080efd492776"));
}

// ---------------------------------------------------------------- the windows
namespace {

struct Reading : Program {
    Reading() {
        put(books / "a.fb2", "<FictionBook><description><title-info><book-title>Mice</book-title><lang>en</lang></title-info></description>"
                             "<body><section><p>Mice went home.</p></section></body></FictionBook>");
        std::filesystem::remove(books / "b.fb2");
        std::filesystem::remove(books / "v.fb2");
        scan();
    }
    void give_dictionary() {
        for (const auto& [end, bytes] : stardict(entries)) put(t.path / path_of("eng-rus" + end), bytes);
        add_dictionary(disk, data / "dictionaries", t.path / "eng-rus.ifo");
    }
};

}  // namespace

TEST_CASE("T translates the word at the cursor, the selection, or a word that is typed") {
    Reading p;
    p.give_dictionary();
    p.run("Enter Right Enter t");
    CHECK(p.shows("мышь"));
    CHECK(p.shows("Mice went home"));               // the window does not cover the line
    p.run("Enter Right Enter Right т");              // another layout is not a T
    CHECK_FALSE(p.shows("идти"));
    p.run("Enter Right Enter Right 'е'");           // the key of T in the Russian layout
    CHECK(p.shows("идти, ехать"));
    p.run("Enter Right S-Right S-Right t");         // the phrase is not there, its words are
    CHECK(p.shows("мышь"));
    CHECK(p.shows("идти, ехать"));
    p.run("Enter t 'running' Enter t 'book' Enter");
    CHECK(p.showed("бежать"));
    p.run("Enter Right Enter Enter");
    CHECK(p.shows("Translate"));
}

TEST_CASE("a word that is not in the dictionaries: the ones that look like it are offered") {
    Reading p;
    p.give_dictionary();
    p.run("Enter t 'bok' Enter Enter");
    CHECK(p.showed("Not found: bok"));
    CHECK(p.shows("книга"));
    p.run("Enter t 'zzz' Enter Enter");
    CHECK(p.showed("Not found: zzz"));
    CHECK_FALSE(p.shows("Not found"));
}

TEST_CASE("a dictionary is downloaded, switched off and on, and deleted") {
    Reading p;
    const std::string archive = tar(stardict(entries), "eng-rus");
    const auto site = [&](const std::string& sum) {
        auto net = std::make_unique<FakeNet>();
        net->answers = {{"freedict-database.json", R"([{"name": "eng-rus", "headwords": "4", "releases": [
            {"platform": "stardict", "date": "2", "URL": "https://x.org/new.tar.xz", "size": "100", "checksum": ")" + sum + R"("},
            {"platform": "stardict", "date": "1", "URL": "https://x.org/old.tar.xz"}, {"platform": "src", "URL": "https://x.org/s"}]},
            {"name": "eng-fra", "headwords": "9", "releases": []}, 5, {"software": 1}])"}, {"new.tar.xz", archive}};
        p.site = std::move(net);
    };
    site(std::string(128, '0'));
    p.run("Enter t Enter Enter Enter");
    CHECK(p.shows("the file arrived damaged"));
    site(sha512(archive) + "  new.tar.xz");
    p.run("Enter t Enter Enter Enter Enter Esc 'mice' Enter");
    CHECK(p.showed("English - Русский  4 words, "));
    CHECK(p.showed("The dictionary is added: FreeDict: English - Русский"));
    CHECK(p.shows("мышь"));
    p.run("M-l 'd' Enter Down Down Enter Esc Esc Enter t");
    CHECK(p.shows("switched off. Switch them on?"));
    p.run("M-l 'd' Enter End Enter Enter");
    CHECK(dictionaries_in(p.data / "dictionaries").good.size() == 1);       // the first answer is No
    p.run("M-l 'd' Enter End Enter 'y'");
    CHECK(dictionaries_in(p.data / "dictionaries").good.empty());
}

TEST_CASE("a dictionary is added from a file; a wrong file is told about") {
    Reading p;
    for (const auto& [end, data] : stardict(entries)) put(p.t.path / path_of("eng-rus" + end), data);
    put(p.t.path / "bad.zip", "PK");
    p.run("M-l 'd' Down Enter '" + utf8_of(p.t.path / "eng-rus.ifo") + "' Enter Enter Enter '" + utf8_of(p.t.path / "bad.zip") + "' Enter");
    CHECK(p.showed("The dictionary is added"));
    CHECK(p.shows("the file is damaged"));
}
