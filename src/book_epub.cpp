// EPUB 2 and 3.
#include <algorithm>
#include <iterator>

#include "parsing.h"

namespace dorli::parsing {

namespace {

struct Entry {
    Text file;
    Text id;
    Text title;
};

Entry toc_entry(TextView href, const Text& page, Text title) {
    const Text full = unquote(href);
    const std::size_t hash = full.find(U'#');
    const Text path = full.substr(0, hash);
    return {path.empty() ? page : path_normal(path_join(path_dir(page), path)),
            hash == full.npos ? Text() : full.substr(hash + 1), std::move(title)};
}

// The table of contents of EPUB 3.
std::vector<Entry> read_nav(Zip& zip, const Text& path) {
    std::vector<Entry> out;
    const Xml xml(zip.read(path));
    for (Element* nav : all_elements(xml.root())) {
        if (nav->name() != U"nav") continue;
        const auto type = std::find_if(nav->attributes.begin(), nav->attributes.end(),
                                       [](const auto& a) { return a.first.ends_with(U"type"); });
        if (type != nav->attributes.end()) {
            const std::vector<Text> words = split_words(type->second);
            if (std::find(words.begin(), words.end(), U"toc") == words.end()) continue;
        }
        for (const Element* a : all_elements(*nav)) {
            const TextView to = a->get_or(U"href");
            if (a->name() != U"a" || to.empty()) continue;
            Text title = clean(inner_text(*a));
            if (!title.empty()) out.push_back(toc_entry(to, path, std::move(title)));
        }
        if (!out.empty()) break;
    }
    return out;
}

// The table of contents of EPUB 2.
std::vector<Entry> read_ncx(Zip& zip, const Text& path) {
    std::vector<Entry> out;
    const Xml xml(zip.read(path));
    for (const Element* point : all_elements(xml.root())) {
        if (point->name() != U"navPoint") continue;
        const Element* label = child(point, U"navLabel");
        const Element* content = child(point, U"content");
        if (!label || !content) continue;
        Text title = clean(inner_text(*label));
        if (!title.empty()) out.push_back(toc_entry(content->get_or(U"src"), path, std::move(title)));
    }
    return out;
}

std::vector<Entry> read_toc(Zip& zip, const Text& nav, const Text& ncx) {
    std::vector<Entry> out;
    for (const auto& [path, read] : {std::pair{&nav, &read_nav}, std::pair{&ncx, &read_ncx}}) {
        if (path->empty() || !out.empty()) continue;
        try {
            out = read(zip, *path);
        } catch (const ZipTooLarge&) {
            throw;
        } catch (const std::runtime_error&) {       // the book can be read without it
        }
    }
    return out;
}

// The level of the headings of the chapters in the table of contents, 0 if it is not known.
int toc_level(const std::vector<Item>& items, const Breaks& breaks) {
    int level = 0;
    bool pending = false;
    for (const Item& it : items) {
        if (std::any_of(it.ids.begin(), it.ids.end(), [&](const Text& id) { return breaks.contains(id); })) pending = true;
        if (it.type == Item::Type::ids || it.kind == Kind::gap || it.kind == Kind::separator) continue;
        if (it.kind == Kind::heading && pending) level = level ? std::min(level, it.level) : it.level;
        pending = false;
    }
    return level;
}

// The first page often only repeats the title and the author, and the reader shows them anyway.
void drop_title_page(RawBook& book) {
    if (book.chapters.empty() || book.chapters[0].blocks.size() > 6) return;
    const RawChapter& ch = book.chapters[0];
    const std::vector<Text> found = word_runs(lower(book.title + U" " + book.author));
    std::set<Text> words(found.begin(), found.end());
    if (words.empty()) return;
    words.insert({U"by", U"the", U"a", U"of"});
    std::vector<Text> texts;
    for (const RawBlock& b : ch.blocks) texts.push_back(unmark(b.text));
    if (ch.title && !ch.title->empty()) texts.push_back(unmark(*ch.title));
    const bool known = std::all_of(texts.begin(), texts.end(), [&](const Text& t) {
        const std::vector<Text> own = word_runs(lower(t));
        return std::all_of(own.begin(), own.end(), [&](const Text& w) { return words.contains(w); });
    });
    if (!texts.empty() && known) book.chapters.erase(book.chapters.begin());
}

void add_page(RawBook& book, const Text& path, TextView page, const std::vector<Entry>* toc) {
    const std::vector<Item> items = html_items(page, book.marks, path);
    std::optional<Text> first_title;
    Breaks breaks;
    for (const Entry& e : toc ? *toc : std::vector<Entry>()) {
        if (!e.id.empty()) {
            breaks[e.id] = e.title;
        } else if (!first_title) {
            first_title = e.title;
        }
    }
    const int level = !breaks.empty() ? toc_level(items, breaks) : toc ? 0 : 1;
    std::vector<RawChapter> found = to_chapters(items, level, first_title, breaks.empty() ? nullptr : &breaks);
    auto from = found.begin();
    if (!from->title && !book.chapters.empty()) {
        // a text that is not in the table of contents goes on with the chapter before it
        auto& last = book.chapters.back().blocks;
        if (!from->blocks.empty()) {
            add(last, Kind::gap, {});
            std::move(from->blocks.begin(), from->blocks.end(), std::back_inserter(last));
        }
        ++from;
    }
    std::move(from, found.end(), std::back_inserter(book.chapters));
}

}  // namespace

std::pair<Text, Xml> epub_package(Zip& zip) {
    Text path;
    if (zip.has(U"META-INF/container.xml")) {
        const Xml container(zip.read(U"META-INF/container.xml"));
        for (const Element* e : all_elements(container.root())) {
            if (e->name() != U"rootfile" || e->get_or(U"full-path").empty()) continue;
            path = e->get_or(U"full-path");
            break;
        }
    }
    if (path.empty()) {
        const auto found = std::find_if(zip.names().begin(), zip.names().end(),
                                        [](const Text& n) { return lower(n).ends_with(U".opf"); });
        if (found == zip.names().end()) throw BookError("not an EPUB: no package file");
        path = *found;
    }
    Xml xml(zip.read(path));
    return {std::move(path), std::move(xml)};
}

RawBook load_epub(Zip& zip) {
    const auto [package_path, package] = epub_package(zip);
    const Text base = path_dir(package_path);
    RawBook book("epub");
    if (Element* meta = child(&package.root(), U"metadata")) {
        for (const Element* e : all_elements(*meta)) {
            if (e->name() == U"title" && book.title.empty()) {
                book.title = clean(inner_text(*e));
            } else if (e->name() == U"creator") {
                const Text author = clean(inner_text(*e));
                if (author.empty() || book.author.find(author) != book.author.npos) continue;
                if (!book.author.empty()) book.author += U", ";
                book.author += author;
            }
        }
    }
    struct File {
        Text path, type;
    };
    std::map<Text, File> files;
    Text nav, ncx;
    if (const Element* manifest = child(&package.root(), U"manifest")) {
        for (const Element* e : children(manifest, U"item")) {
            const File file{path_normal(path_join(base, unquote(e->get_or(U"href")))), Text(e->get_or(U"media-type"))};
            if (const auto id = e->get(U"id")) files[Text(*id)] = file;
            const std::vector<Text> properties = split_words(e->get_or(U"properties"));
            if (std::find(properties.begin(), properties.end(), U"nav") != properties.end()) nav = file.path;
            if (file.type == U"application/x-dtbncx+xml") ncx = file.path;
        }
    }
    const Element* spine = child(&package.root(), U"spine");
    if (spine && ncx.empty()) {
        const auto it = files.find(Text(spine->get_or(U"toc")));
        if (spine->get(U"toc") && it != files.end()) ncx = it->second.path;
    }
    std::map<Text, std::vector<Entry>> toc;         // by file
    for (Entry& e : read_toc(zip, nav, ncx)) {
        Text file = e.file;
        toc[std::move(file)].push_back(std::move(e));
    }
    for (const Element* e : children(spine, U"itemref")) {
        const auto it = files.find(Text(e->get_or(U"idref")));
        if (!e->get(U"idref") || it == files.end()) continue;
        const auto& [path, type] = it->second;
        if (type.find(U"html") == type.npos && !ends_with_any(lower(path), {U".html", U".htm", U".xhtml", U".xml"})) continue;
        if (!zip.has(path)) continue;
        std::string data;
        try {
            data = zip.read(path);
        } catch (const ZipTooLarge&) {
            throw;
        } catch (const ZipError&) {         // the other chapters can still be read
            ++book.damaged;
            continue;
        }
        const auto entries = toc.find(path);
        add_page(book, path, xml_text(data), entries == toc.end() ? nullptr : &entries->second);
    }
    drop_title_page(book);
    return book;
}

}  // namespace dorli::parsing
