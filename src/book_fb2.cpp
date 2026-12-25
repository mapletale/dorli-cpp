// FictionBook 2.
#include <algorithm>

#include "parsing.h"

namespace dorli::parsing {

namespace {

using Blocks = std::vector<RawBlock>;

void add_plain(const Element& e, Text& out) {
    const TextView tag = e.name();
    if (tag != U"image") {
        const bool note = tag == U"a" && (e.get_or(U"type") == U"note" ||
                                          std::any_of(e.attributes.begin(), e.attributes.end(), [](const auto& a) {
                                              return a.first.ends_with(U"href") && a.second.starts_with(U'#');
                                          }));
        if (note) {
            const Text text = inner_text(e);
            const Text t = clean(text);
            out += !t.empty() && unmark(t).size() <= 6 ? bracket(t) : text;
        } else {
            out += e.text;
            for (const Element* c : e.children) add_plain(*c, out);
        }
    }
    out += e.tail;
}

// The first or the last piece of visible text inside, or nullptr.
Text* first_text(Element& e) {
    if (!is_blank(e.text)) return &e.text;
    for (Element* c : e.children) {
        Text* found = c->name() == U"image" ? nullptr : first_text(*c);
        if (found) return found;
        if (!is_blank(c->tail)) return &c->tail;
    }
    return nullptr;
}

Text* last_text(Element& e) {
    for (auto it = e.children.rbegin(); it != e.children.rend(); ++it) {
        Element* c = *it;
        if (!is_blank(c->tail)) return &c->tail;
        Text* found = c->name() == U"image" ? nullptr : last_text(*c);
        if (found) return found;
    }
    return is_blank(e.text) ? nullptr : &e.text;
}

// Puts marks into the text of the links and of the places they lead to.
void mark_links(const Element& root, Marks& marks) {
    std::vector<Element*> links;
    std::set<Text> wanted;
    const std::vector<Element*> bodies = children(&root, U"body");
    std::vector<Element*> all;
    for (Element* body : bodies) {
        for (Element* e : all_elements(*body)) {
            all.push_back(e);
            if (e->name() != U"a") continue;
            const Text to = href(*e);
            if (to.empty()) continue;
            links.push_back(e);
            wanted.insert(to.substr(1));
        }
    }
    for (Element* e : all) {
        const Text id(e->get_or(U"id"));
        if (id.empty() || !wanted.contains(id)) continue;
        if (Text* text = first_text(*e)) *text = marks.target(Key{false, {}, id}) + Text(lstrip(*text));
    }
    for (Element* e : links) {
        const Text to = href(*e);
        std::optional<Key> key;
        if (to.starts_with(U'#')) {
            key = Key{false, {}, to.substr(1)};
        } else if (is_address(to)) {
            key = Key{true, {}, to};
        }
        const Text mark = marks.link(key);
        if (mark.empty()) continue;
        if (Text* text = first_text(*e)) {
            text->insert(text->size() - lstrip(*text).size(), mark);
            Text* last = last_text(*e);
            last->insert(rstrip(*last).size(), 1, end_mark);
        }
    }
}

Text title_of(const Element* title) {
    if (!title) return {};
    std::vector<Text> lines;
    for (const Element* p : children(title, U"p")) {
        Text line = plain(p);
        if (!line.empty()) lines.push_back(std::move(line));
    }
    if (lines.empty()) return plain(title);
    if (lines.size() == 1) return lines[0];
    for (Text& line : lines) line.erase(line.find_last_not_of(U'.') + 1);
    return join(lines, U". ");
}

void add_block(const Element& e, Blocks& blocks, bool quote = false);

void add_section(const Element& section, Blocks& blocks, bool note = false) {
    const Text title = title_of(child(&section, U"title"));
    bool first = true;
    for (const Element* e : section.children) {
        const TextView tag = e->name();
        if (tag == U"title") {
            if (!note) add(blocks, Kind::heading, title);
        } else if (tag == U"section") {
            add_section(*e, blocks, note);
        } else if (note && first && !title.empty() && tag == U"p") {        // "1. text of the note"
            add(blocks, Kind::paragraph, title + (title.ends_with(U'.') ? U" " : U". ") + plain(e));
            first = false;
        } else {
            first = false;
            add_block(*e, blocks);
        }
    }
    if (note && first) add(blocks, Kind::paragraph, title);
}

void add_poem(const Element& poem, Blocks& blocks) {
    add(blocks, Kind::gap, {});
    for (const Element* c : poem.children) {
        const TextView tag = c->name();
        if (tag == U"title") {
            add(blocks, Kind::heading, title_of(c));
        } else if (tag == U"epigraph") {
            add_block(*c, blocks);
        } else if (tag == U"stanza") {
            for (const Element* v : c->children) {
                if (v->name() == U"v") {
                    add(blocks, Kind::verse, U"    " + plain(v));
                } else if (v->name() == U"title" || v->name() == U"subtitle") {
                    add(blocks, Kind::heading, plain(v));
                }
            }
            add(blocks, Kind::gap, {});
        } else if (tag == U"text-author" || tag == U"date") {
            add(blocks, Kind::author, plain(c));
        }
    }
    add(blocks, Kind::gap, {});
}

void add_block(const Element& e, Blocks& blocks, bool quote) {
    const TextView tag = e.name();
    if (tag == U"subtitle") {
        const Text text = plain(&e);
        add(blocks, is_separator(text) ? Kind::separator : Kind::heading, text);
    } else if (tag == U"empty-line" || tag == U"image") {
        // authors use empty lines for spacing; the reader adds its own
    } else if (tag == U"poem") {
        add_poem(e, blocks);
    } else if (tag == U"epigraph" || tag == U"cite" || tag == U"annotation") {
        for (const Element* c : e.children) {
            if (c->name() == U"text-author") {
                add(blocks, Kind::author, plain(c));
            } else {
                add_block(*c, blocks, true);
            }
        }
        add(blocks, Kind::gap, {});
    } else if (tag == U"text-author") {
        add(blocks, Kind::author, plain(&e));
    } else if (tag == U"table") {
        for (const Element* row : e.children) {
            std::vector<Text> cells;
            for (const Element* cell : row->children) {
                Text text = plain(cell);
                if (!text.empty()) cells.push_back(std::move(text));
            }
            add(blocks, Kind::paragraph, join(cells, U" | "));
        }
    } else if (tag == U"section") {
        add_section(e, blocks);
    } else {
        add(blocks, quote ? Kind::quote : Kind::paragraph, plain(&e));
    }
}

void add_body(const Element& body, RawBook& book) {
    RawChapter intro;
    for (const Element* e : body.children) {
        const TextView tag = e->name();
        if (tag != U"title" && tag != U"section" && tag != U"image") add_block(*e, intro.blocks);
    }
    // The title of the first body usually repeats the author and the name of the book.
    const Element* title = child(&body, U"title");
    if (title && !book.chapters.empty()) intro.title = title_of(title);
    if (!intro.blocks.empty() || !intro.title.value_or(Text()).empty()) book.chapters.push_back(std::move(intro));
    for (const Element* section : children(&body, U"section")) {
        RawChapter ch;
        Text name = title_of(child(section, U"title"));
        if (!name.empty()) ch.title = std::move(name);
        for (const Element* e : section->children) {
            if (e->name() == U"section") {
                add_section(*e, ch.blocks);
            } else if (e->name() != U"title") {
                add_block(*e, ch.blocks);
            }
        }
        book.chapters.push_back(std::move(ch));
    }
}

// The text between two marks, or nothing.
TextView between(TextView text, TextView start, TextView end) {
    const std::size_t a = text.find(start);
    const std::size_t b = a == text.npos ? a : text.find(end, a);
    return b == text.npos ? TextView() : text.substr(a + start.size(), b - a - start.size());
}

// Cuts out everything from start to end, both included, wherever there is both.
Text without(TextView text, TextView start, TextView end) {
    Text out;
    for (std::size_t i = 0;;) {
        const std::size_t a = text.find(start, i);
        const std::size_t open = a == text.npos ? a : text.find(U'>', a);
        const std::size_t b = open == text.npos ? open : text.find(end, open + 1);
        if (b == text.npos) return out += text.substr(i);
        out += text.substr(i, a - i);
        i = b + end.size();
    }
}

// The last resort for broken files: they are read like HTML.
RawBook load_as_html(Text text) {
    RawBook book("fb2");
    book.title = clean(replace_tags(between(text, U"<book-title>", U"</book-title>"), U""));
    book.author = clean(replace_tags(between(text, U"<author>", U"</author>"), U" "));
    text = without(text, U"<description>", U"</description>");
    text = without(text, U"<binary", U"</binary>");
    static constexpr std::pair<TextView, TextView> tags[] = {
        {U"title>", U"h2>"},   {U"subtitle>", U"h4>"},         {U"v>", U"p>"},           {U"text-author>", U"p>"},
        {U"stanza>", U"blockquote>"}, {U"epigraph>", U"blockquote>"}, {U"cite>", U"blockquote>"}};
    for (const auto& [from, to] : tags) {
        for (const TextView open : {TextView(U"<"), TextView(U"</")}) {
            text = replace_all(text, Text(open) + Text(from), Text(open) + Text(to));
        }
    }
    book.chapters = to_chapters(html_items(text, book.marks), 2);
    return book;
}

}  // namespace

Text href(const Element& e) {
    for (const auto& [key, value] : e.attributes) {
        if (key.ends_with(U"href")) return value;
    }
    return {};
}

Text plain(const Element* e) {
    if (!e) return {};
    Text out = e->text;
    for (const Element* c : e->children) add_plain(*c, out);
    return clean(out);
}

RawBook load_fb2(std::string_view data) {
    const Text text = xml_text(data);
    std::optional<Xml> xml;
    try {
        xml.emplace(TextView(text));
    } catch (const XmlError&) {
        return load_as_html(text);
    }
    const Element& root = xml->root();
    RawBook book("fb2");
    mark_links(root, book.marks);
    if (const Element* info = child(child(&root, U"description"), U"title-info")) {
        book.title = plain(child(info, U"book-title"));
        std::vector<Text> authors;
        for (const Element* a : children(info, U"author")) {
            std::vector<Text> parts;
            for (const TextView part : {TextView(U"first-name"), TextView(U"middle-name"), TextView(U"last-name")}) {
                Text name = plain(child(a, part));
                if (!name.empty()) parts.push_back(std::move(name));
            }
            Text name = parts.empty() ? plain(child(a, U"nickname")) : join(parts, U" ");
            if (!name.empty()) authors.push_back(std::move(name));
        }
        book.author = join(authors, U", ");
    }
    std::vector<const Element*> notes;
    const std::vector<Element*> bodies = children(&root, U"body");
    for (const Element* body : bodies) {
        const Text name = lower(body->get_or(U"name"));
        if (body != bodies.front() && (name == U"notes" || name == U"comments" || name == U"footnotes")) {
            notes.push_back(body);
        } else {
            add_body(*body, book);
        }
    }
    for (const Element* body : notes) {
        RawChapter ch;
        ch.title = title_of(child(body, U"title"));
        if (ch.title->empty()) ch.title = lower(body->get_or(U"name")) == U"notes" ? U"Notes" : U"Comments";
        for (const Element* section : children(body, U"section")) add_section(*section, ch.blocks, true);
        book.chapters.push_back(std::move(ch));
    }
    return book;
}

}  // namespace dorli::parsing
