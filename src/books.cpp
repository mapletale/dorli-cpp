#include "books.h"

#include <algorithm>
#include <iterator>

#include "encodings.h"
#include "parsing.h"
#include "unicode.h"

namespace dorli {

using namespace parsing;

namespace {

constexpr std::string_view book_ends[] = {".fb2",      ".fb2.zip", ".epub", ".docx", ".odt",  ".txt",
                                          ".text",     ".md",      ".markdown", ".htm", ".html", ".xhtml"};

// Takes the marks out of the text and fills the links.
void place_links(RawBook& raw, Book& book) {
    struct Waiting {
        int chapter, block;
        Marks::Found found;
    };
    std::vector<Waiting> links;
    std::map<Key, Place> targets;
    const auto put = [&](int ci, int bi, TextView text) {
        if (std::none_of(text.begin(), text.end(), is_mark)) return to_utf8(text);
        const Marks::Clean clean = raw.marks.take_out(text);
        for (const auto& found : clean.links) {
            if (found.end > found.start) links.push_back({ci, bi, found});
        }
        if (raw.marks.any_links()) {
            for (const auto& [at, key] : clean.targets) targets.try_emplace(*key, Place{ci, bi, static_cast<int>(at)});
        }
        return to_utf8(clean.text);
    };
    for (std::size_t c = 0; c < raw.chapters.size(); ++c) {
        const int ci = static_cast<int>(c);
        Chapter& ch = book.chapters.emplace_back();
        ch.title = put(ci, -1, raw.chapters[c].title.value_or(Text()));
        ch.blocks.reserve(raw.chapters[c].blocks.size());
        int bi = 0;
        for (const RawBlock& b : raw.chapters[c].blocks) ch.blocks.push_back({b.kind, put(ci, bi++, b.text)});
    }
    for (const auto& [ci, bi, found] : links) {
        Link link{static_cast<int>(found.start), static_cast<int>(found.end), {}, {}};
        if (found.key->site) {
            link.address = to_utf8(found.key->id);
        } else {
            const auto it = targets.find(*found.key);
            if (it == targets.end()) continue;
            link.place = it->second;
        }
        book.links[{ci, bi}].push_back(std::move(link));
    }
}

bool is_break(Kind kind) { return kind == Kind::gap || kind == Kind::separator; }

// Drops empty chapters and breaks at their ends.
Book finish(RawBook& raw) {
    std::vector<RawChapter> kept;
    for (RawChapter& ch : raw.chapters) {
        auto& blocks = ch.blocks;
        while (!blocks.empty() && is_break(blocks.back().kind)) blocks.pop_back();
        const auto first = std::find_if(blocks.begin(), blocks.end(), [](const RawBlock& b) { return !is_break(b.kind); });
        blocks.erase(blocks.begin(), first);
        if (!blocks.empty() || !ch.title.value_or(Text()).empty()) kept.push_back(std::move(ch));
    }
    raw.chapters = std::move(kept);
    Book book;
    place_links(raw, book);
    book.title = to_utf8(clean(raw.title));
    book.author = to_utf8(clean(raw.author));
    book.format = raw.format;
    book.damaged = raw.damaged;
    return book;
}

RawBook read_archive(std::string_view data, TextView low) {
    Zip zip(data);
    if (low.ends_with(U".docx")) return load_docx(zip);
    if (low.ends_with(U".odt")) return load_odt(zip);
    if (zip.has(U"META-INF/container.xml") || low.ends_with(U".epub")) return load_epub(zip);
    for (const Text& name : zip.names()) {
        if (lower(name).ends_with(U".fb2")) return load_fb2(zip.read(name));
    }
    throw BookError("no book inside the archive");
}

RawBook read_file(std::string_view data, TextView low, const std::string& codec) {
    const bool archive = data.starts_with("PK");
    if (!archive && ends_with_any(low, {U".epub", U".docx", U".odt", U".fb2.zip"})) {
        throw BookError("the file is damaged or is not really " + to_utf8(upper(low.substr(low.rfind(U'.') + 1))));
    }
    if (archive) return read_archive(data, low);
    if (low.ends_with(U".fb2") || data.substr(0, 2000).find("<FictionBook") != data.npos) return load_fb2(data);
    Text text = decode_file(data, codec).text;
    text = replace_all(replace_all(text, U"\r\n", U"\n"), U"\r", U"\n");
    if (ends_with_any(low, {U".htm", U".html", U".xhtml"})) return load_html(text);
    if (ends_with_any(low, {U".md", U".markdown"})) return load_markdown(text);
    return load_text(text);
}

// "War and Peace.fb2.zip" -> "War and Peace"
TextView without_extension(TextView name, TextView low) {
    if (low.ends_with(U".fb2.zip")) return name.substr(0, name.size() - 8);
    const std::size_t dot = name.rfind(U'.');
    return dot == name.npos || dot + 1 == name.size() ? name : name.substr(0, dot);
}

}  // namespace

const char* kind_name(Kind kind) {
    switch (kind) {
        case Kind::paragraph: return "p";
        case Kind::heading: return "h";
        case Kind::verse: return "v";
        case Kind::quote: return "q";
        case Kind::author: return "a";
        case Kind::gap: return "gap";
        case Kind::separator: return "sep";
    }
    return "";
}

Book load_book(std::string_view path, std::string_view data, const std::string& codec) {
    Text name = from_utf8(path);
#ifdef _WIN32
    name.erase(0, name.find_last_of(U"/\\") + 1);
#else
    name.erase(0, name.rfind(U'/') + 1);
#endif
    const Text low = lower(name);
    Book book;
    try {
        RawBook raw = read_file(data, low, codec);
        if (raw.title.empty()) raw.title = without_extension(name, low);
        book = finish(raw);
    } catch (const BookError&) {
        throw;
    } catch (const std::runtime_error& e) {         // ZipError, XmlError
        throw BookError(std::string("damaged file: ") + e.what());
    }
    if (std::all_of(book.chapters.begin(), book.chapters.end(), [](const Chapter& ch) { return ch.blocks.empty(); })) {
        throw BookError(book.damaged ? "damaged file: no chapter can be read" : "no text found");
    }
    return book;
}

bool can_read(std::string_view name) {
    const std::string low = to_utf8(lower(from_utf8(name)));
    return std::any_of(std::begin(book_ends), std::end(book_ends), [&](std::string_view e) { return low.ends_with(e); });
}

std::vector<std::string> note_text(const Book& book, const Place& place) {
    const Chapter& ch = book.chapters.at(static_cast<std::size_t>(place.chapter));
    std::vector<std::string> out;
    if (place.block < 0) {
        out.push_back(ch.title);
        for (std::size_t i = 0; i < std::min<std::size_t>(3, ch.blocks.size()); ++i) {
            if (!ch.blocks[i].text.empty()) out.push_back(ch.blocks[i].text);
        }
        return out;
    }
    std::set<int> starts;       // of the other notes
    for (const auto& [from, links] : book.links) {
        for (const Link& link : links) {
            if (link.address.empty() && link.place.chapter == place.chapter) starts.insert(link.place.block);
        }
    }
    out.push_back(ch.blocks.at(static_cast<std::size_t>(place.block)).text);
    const int end = std::min(static_cast<int>(ch.blocks.size()), place.block + 30);
    for (int n = place.block + 1; n < end; ++n) {
        const Block& b = ch.blocks[static_cast<std::size_t>(n)];
        if (starts.contains(n) || b.kind == Kind::heading) break;
        if (!b.text.empty()) out.push_back(b.text);
    }
    return out;
}

std::size_t byte_offset(std::string_view text, int position) {
    std::size_t at = 0;
    for (; position > 0 && at < text.size(); --position) at += decode(text, at).size;
    return at;
}

}  // namespace dorli
