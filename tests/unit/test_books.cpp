#include <catch2/catch_test_macros.hpp>

#include "archive.h"
#include "bookinfo.h"
#include "books.h"
#include "encodings.h"
#include "temporary.h"
#include "zipped.h"

using namespace dorli;

namespace {

const std::string container =
    "<container><rootfiles><rootfile full-path='OEBPS/x.opf'/></rootfiles></container>";

Files epub(const std::string& pages) {
    return {{"META-INF/container.xml", container},
            {"OEBPS/x.opf",
             "<package xmlns:dc='http://purl.org/dc/elements/1.1/'><metadata><dc:title>Повесть</dc:title></metadata><manifest>"
             "<item id='a' href='a.xhtml' media-type='application/xhtml+xml'/><item id='b' href='b.xhtml' "
             "media-type='application/xhtml+xml'/><item id='up' href='../../../etc/passwd' media-type='application/xhtml+xml'/>"
             "</manifest><spine>" + pages + "</spine></package>"},
            {"OEBPS/a.xhtml", "<html><head><title/><script src='x.js'/></head><body><h1>One</h1><p>Текст первой главы, "
                              "которого хватит на то, чтобы его сжать: слово слово слово слово слово</p></body></html>"},
            {"OEBPS/b.xhtml", "<html><body><h1>Two</h1><p>Second</p></body></html>"}};
}

std::string all_text(const Book& book) {
    std::string out;
    for (const Chapter& ch : book.chapters) {
        out += ch.title + "\n";
        for (const Block& b : ch.blocks) out += b.text + "\n";
    }
    return out;
}

const std::string text = "Мы стояли в местечке. Жизнь армейского офицера известна. Утром ученье, манеж; ёлка.";

std::string encoded(const std::string& utf8, std::string_view codec) {
    // the tables only read, so every byte is tried
    std::string out;
    for (const char32_t c : from_utf8(utf8)) {
        for (int b = 0; b < 256; ++b) {
            const char byte = static_cast<char>(b);
            try {
                if (decode_text({&byte, 1}, codec, OnError::fail) == Text(1, c)) {
                    out += byte;
                    break;
                }
            } catch (const DecodeError&) {
            }
        }
    }
    return out;
}

}  // namespace

TEST_CASE("Old Russian encodings are found out") {
    for (const char* codec : {"cp1251", "koi8_r", "cp866"}) {
        const std::string data = encoded(text, codec);
        CHECK(detect_codec(data) == codec);
        CHECK(load_book("a.txt", data).chapters.at(0).blocks.at(0).text == text);
    }
    CHECK(load_book("a.txt", text).chapters.at(0).blocks.at(0).text == text);
    std::string wide = "\xFF\xFE", big = "\xFE\xFF";
    for (const char32_t c : from_utf8(text)) {
        wide += {static_cast<char>(c & 0xFF), static_cast<char>(c >> 8)};
        big += {static_cast<char>(c >> 8), static_cast<char>(c & 0xFF)};
    }
    CHECK(load_book("a.txt", wide).chapters.at(0).blocks.at(0).text == text);
    CHECK(load_book("a.txt", big).chapters.at(0).blocks.at(0).text == text);
}

TEST_CASE("Names of encodings") {
    CHECK(codec_name("Windows-1251") == "cp1251");
    CHECK(codec_name("KOI8-R") == "koi8_r");
    CHECK(codec_name("UTF8") == "utf-8");
    CHECK(codec_name("ISO-8859-1") == "latin_1");
    CHECK(codec_name("no-such").empty());
    CHECK(codec_name("").empty());
}

TEST_CASE("FB2 with notes, verse and a wrong encoding name") {
    const std::string data =
        "<?xml version='1.0' encoding='windows-1251'?><FictionBook xmlns:l='http://www.w3.org/1999/xlink'><description><title-info>"
        "<author><first-name>Александр</first-name><last-name>Пушкин</last-name></author><book-title>Повести</book-title>"
        "</title-info></description><body><section><title><p>Выстрел</p></title><p>Абзац со сноской<a l:href='#n1' type='note'>1</a>.</p>"
        "<poem><stanza><v>На берегу</v></stanza></poem></section></body>"
        "<body name='notes'><section id='n1'><title><p>1</p></title><p>Текст сноски.</p></section></body></FictionBook>";
    const Book book = load_book("a.fb2", data);
    CHECK(book.title == "Повести");
    CHECK(book.author == "Александр Пушкин");
    REQUIRE(book.chapters.size() == 2);
    CHECK(book.chapters[0].title == "Выстрел");
    CHECK(book.chapters[0].blocks[0].text == "Абзац со сноской[1].");
    CHECK(book.chapters[0].blocks[2].text == "    На берегу");
    const Link& link = book.links.at({0, 0}).at(0);
    CHECK(link.start == 16);
    const std::string& p = book.chapters[0].blocks[0].text;
    CHECK(p.substr(byte_offset(p, link.start), 3) == "[1]");
    CHECK(note_text(book, link.place) == std::vector<std::string>{"1. Текст сноски."});
    const BookInfo info = read_info("a.fb2", data);
    CHECK(info.sort == std::vector<std::string>{"Пушкин Александр"});
}

TEST_CASE("A page goes on after empty <title/> and <script/>") {
    const Book book = load_book("a.epub", zipped(epub("<itemref idref='a'/><itemref idref='b'/>")));
    REQUIRE(book.chapters.size() == 2);
    CHECK(book.chapters[0].title == "One");
    CHECK(book.chapters[0].blocks.size() == 1);
}

TEST_CASE("A few bytes that are not text do not close an FB2 book") {
    std::string paragraphs;
    for (int i = 0; i < 20; ++i) paragraphs += "<p>" + text + "</p>";
    const Book book = load_book("a.fb2", "<FictionBook><body><section>" + paragraphs + "<p>x\xD0y</p></section></body></FictionBook>");
    CHECK(book.chapters.at(0).blocks.size() == 21);
    CHECK(book.chapters[0].blocks[20].text == "x\uFFFDy");
}

TEST_CASE("Bytes that are not text stay in a text file") {
    const std::string data = text + " " + text + " \xFF.";
    CHECK(load_book("a.txt", data).chapters.at(0).blocks.at(0).text == text + " " + text + " \U0010DCFF.");
}

TEST_CASE("The other chapters of a damaged book are read") {
    const std::string whole = zipped(epub("<itemref idref='a'/><itemref idref='b'/>"));
    std::string data = whole;
    const std::size_t at = data.find("OEBPS/a.xhtml") + 40;
    for (std::size_t i = 0; i < 12; ++i) data[at + i] = '\xFF';
    const Book book = load_book("a.epub", data);
    CHECK(book.damaged == 1);
    CHECK(book.chapters.at(0).title == "Two");

    data = whole;
    data.erase(at, 5);                      // lost bytes move everything after them
    CHECK(all_text(load_book("a.epub", data)).find("Second") != std::string::npos);
    data = whole;
    data.insert(at, "something else");
    CHECK(all_text(load_book("a.epub", data)).find("Second") != std::string::npos);
}

TEST_CASE("Any damage of an archive is a BookError") {
    const std::string whole = zipped(epub("<itemref idref='a'/><itemref idref='b'/>"));
    for (std::size_t at = 2; at < whole.size(); at += 3) {
        for (const int how : {0, 1, 2}) {
            std::string data = whole;
            if (how == 0) data.resize(at);
            if (how == 1) data.replace(at, 4, "\xFF\xFF\xFF\xFF");
            if (how == 2) data.erase(at, 1);
            try {
                const Book book = load_book("a.epub", data);
                CHECK_FALSE(book.chapters.empty());
            } catch (const BookError& e) {
                CHECK_FALSE(std::string(e.what()).empty());
            }
            try {
                read_info("a.epub", data);
                read_cover("a.epub", data);
            } catch (const BookError&) {
            }
        }
    }
}

TEST_CASE("Harmful archives") {
    SECTION("a path that leads out of the archive is only a name") {
        const Book book = load_book("a.epub", zipped(epub("<itemref idref='up'/><itemref idref='b'/>")));
        CHECK(all_text(book) == "Two\nSecond\n");
    }
    SECTION("an archive that unpacks into too much") {
        const std::string bomb = zipped({{"a.fb2", std::string(5'000'000, 'a')}, {"b", "small"}});
        CHECK(bomb.size() < 50'000);
        Zip zip(bomb, 1'000'000);
        CHECK_THROWS_AS(zip.read(U"a.fb2"), ZipTooLarge);
        Zip twice(bomb, 6'000'000);         // the limit is for all the files together
        CHECK(twice.read(U"a.fb2").size() == 5'000'000);
        CHECK_THROWS_AS(twice.read(U"a.fb2"), ZipTooLarge);
    }
    SECTION("a false size") {
        std::string data = zipped({{"a.txt", std::string(100'000, 'a')}});
        const std::size_t list = data.rfind("PK\1\2");
        for (std::size_t i = 0; i < 4; ++i) data[list + 24 + i] = i == 3 ? '\x7F' : '\xFF';       // 2 GB
        Zip zip(data);
        std::size_t size = 0;
        try {
            size = zip.read(U"a.txt").size();
        } catch (const ZipError&) {
        }
        CHECK(size <= 100'000);
    }
    SECTION("entities that grow") {
        std::string dtd = "<!DOCTYPE x [<!ENTITY a0 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa'>";
        for (int i = 1; i < 12; ++i) {
            dtd += "<!ENTITY a" + std::to_string(i) + " '";
            for (int k = 0; k < 10; ++k) dtd += "&a" + std::to_string(i - 1) + ";";
            dtd += "'>";
        }
        const Book book = load_book("a.fb2", dtd + "]><FictionBook><body><p>&a11; text</p></body></FictionBook>");
        CHECK(all_text(book).size() < 10'000);
    }
    SECTION("elements inside elements without an end") {
        std::string deep;
        for (int i = 0; i < 200'000; ++i) deep += "<section>";
        CHECK_NOTHROW(load_book("a.html", deep + "text"));
        CHECK_NOTHROW(load_book("a.fb2", "<FictionBook><body>" + deep + "text"));
    }
}

TEST_CASE("Files that are not books") {
    CHECK_THROWS_AS(load_book("x.epub", "PK\3\4garbage"), BookError);
    CHECK_THROWS_AS(load_book("x.epub", "text"), BookError);
    CHECK_THROWS_AS(load_book("e.txt", "\n\n  \n"), BookError);
    CHECK_THROWS_AS(load_book("e.txt", ""), BookError);
    CHECK_THROWS_AS(read_info("e.txt", std::string("a\0b", 3)), BookError);
}

TEST_CASE("Facts next to a book") {
    BookInfo info = read_info("Лев Толстой - Война и мир.txt", text);
    CHECK(info.title == "Война и мир");
    CHECK(info.authors == std::vector<std::string>{"Лев Толстой"});
    add_sidecar(
        "<package><metadata><title>Hyperion</title><creator role='aut' file-as='Simmons, Dan'>Dan Simmons</creator>"
        "<subject>SF</subject><meta name='calibre:rating' content='8.0'/></metadata></package>", info);
    CHECK(info.title == "Hyperion");
    CHECK(info.sort == std::vector<std::string>{"Simmons Dan"});
    CHECK(info.tags == std::vector<std::string>{"SF"});
    CHECK(info.rating == 4);
    const BookInfo before = info;
    add_sidecar("<package><metadata>", info);
    CHECK(info.title == before.title);
}

TEST_CASE("The file with facts is found") {
    const Temporary folder;
    Disk disk;
    const Path book = folder.path / path_of("Книга.fb2.zip");
    CHECK(sidecar_path(book).empty());
    disk.write(folder.path / "metadata.opf", "x", false);
    CHECK(sidecar_path(book) == folder.path / "metadata.opf");
    disk.write(folder.path / path_of("Книга.opf"), "x", false);
    CHECK(sidecar_path(book) == folder.path / path_of("Книга.opf"));
}

TEST_CASE("Facts of books that other programs open") {
    using Names = std::vector<std::string>;
    // The Info dictionary, one that is packed, and an XMP packet.
    BookInfo info = read_info("x.pdf",
                              "%PDF-1.4\n1 0 obj\n<< /Title (War \\(and\\) Peace) /Author (Leo Tolstoy; A. Maude) "
                              "/Keywords (War, Classics) >>\nendobj\ntrailer << /Info 1 0 R >>");
    CHECK(info.title == "War (and) Peace");
    CHECK(info.authors == Names{"Leo Tolstoy", "A. Maude"});
    CHECK(info.genres == Names{"War", "Classics"});
    CHECK(info.format == "pdf");
    CHECK(read_info("x.pdf", "%PDF-1.4 1 0 obj <</Title <FEFF041C 0438 0440>>> endobj /Info 1 0 R").title == "Мир");
    info = read_info("x.pdf",
                     "%PDF-1.4 <x:xmpmeta xmlns:x='adobe:ns:meta/' xmlns:dc='http://purl.org/dc/elements/1.1/' xmlns:r='r'>"
                     "<dc:title><r:Alt><r:li>Walden</r:li></r:Alt></dc:title>"
                     "<dc:creator><r:Seq><r:li>H. D. Thoreau</r:li></r:Seq></dc:creator></x:xmpmeta>");
    CHECK(info.title == "Walden");
    CHECK(info.authors == Names{"H. D. Thoreau"});
    // The name of a Word document is not a title.
    info = read_info("Лем - Солярис.pdf", "%PDF-1.4\n1 0 obj << /Title (Microsoft Word - ch1.doc) >> endobj /Info 1 0 R");
    CHECK(info.title == "Солярис");
    CHECK(info.authors == Names{"Лем"});
    CHECK_THROWS_AS(read_info("x.pdf", "<html>"), BookError);

    info = read_info("x.rtf", "{\\rtf1\\ansi\\ansicpg1251{\\info{\\title \\'cc\\'e8\\'f0}{\\author \\u1051?\\u1077?\\u1084?}}}");
    CHECK(info.title == "Мир");
    CHECK(info.authors == Names{"Лем"});
    CHECK(read_info("x.rtf", "{\\rtf1{\\info{\\title \\u-10179?\\u-8704?}}}").title == "\U0001F600");
    CHECK(read_info("Имя.rtf", "{\\rtf1\\ansicpg99999{\\info{\\title \\'cc}}}").title == "Имя");

    CHECK(read_info("Lem - Solaris.djv", "AT&TFORM....DJVM").format == "djvu");
    CHECK(read_info("a.cbz", "PK").title == "a");
    CHECK_THROWS_AS(read_info("x.djvu", "nothing"), BookError);
    CHECK_THROWS_AS(read_info("x.mobi", std::string(300, 'x')), BookError);
}
