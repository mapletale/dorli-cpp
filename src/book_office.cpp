// DOCX and ODT.
#include <algorithm>
#include <iterator>

#include "parsing.h"
#include "regex.h"

namespace dorli::parsing {

namespace {

constexpr TextView word_space = U"{http://schemas.openxmlformats.org/wordprocessingml/2006/main}";
constexpr TextView text_space = U"{urn:oasis:names:tc:opendocument:xmlns:text:1.0}";
constexpr TextView office_space = U"{urn:oasis:names:tc:opendocument:xmlns:office";

Text word(TextView name) { return Text(word_space) + Text(name); }
Text odt(TextView name) { return Text(text_space) + Text(name); }

Element* find(const Element* e, const Text& tag) {
    if (!e) return nullptr;
    const auto it = std::find_if(e->children.begin(), e->children.end(), [&](const Element* c) { return c->tag == tag; });
    return it == e->children.end() ? nullptr : *it;
}

std::vector<Element*> all_with(Element& e, const Text& tag) {
    std::vector<Element*> out = all_elements(e);
    std::erase_if(out, [&](const Element* x) { return x->tag != tag; });
    return out;
}

// A whole number, as int() of Python reads it.
std::optional<int> number(TextView text) {
    TextView s = strip(text);
    const bool minus = s.starts_with(U'-');
    if (minus || s.starts_with(U'+')) s.remove_prefix(1);
    if (s.empty() || s.size() > 6 || !std::all_of(s.begin(), s.end(), is_digit)) return std::nullopt;
    int n = 0;
    for (const char32_t c : s) n = n * 10 + digit_value(c);
    return minus ? -n : n;
}

// A part that a document may do without. Nothing if it is not there or is damaged.
std::optional<Xml> optional_part(Zip& zip, TextView name) {
    if (!zip.has(name)) return std::nullopt;
    try {
        return Xml(zip.read(name));
    } catch (const ZipTooLarge&) {
        throw;
    } catch (const std::runtime_error&) {
        return std::nullopt;
    }
}

std::vector<Text> visible_lines(TextView text) {
    std::vector<Text> lines = split_lines(text);
    std::erase_if(lines, [](const Text& l) { return is_blank(l); });
    return lines;
}

// A paragraph with line ends inside is verse.
void add_paragraph(std::vector<Item>& items, const Text& text, Kind kind, bool whole) {
    const std::vector<Text> lines = visible_lines(text);
    if (lines.size() > 1) {
        for (const Text& line : lines) items.push_back(item(Kind::verse, U"  " + clean(line)));
        items.push_back(item(Kind::gap, {}));
    } else if (!lines.empty()) {
        items.push_back(item(kind, whole ? text : lines[0]));
    }
}

void add_row(std::vector<Item>& items, std::vector<Text> cells) {
    std::erase_if(cells, [](const Text& c) { return c.empty(); });
    if (!cells.empty()) items.push_back(item(Kind::paragraph, join(cells, U" | ")));
}

// ---------------------------------------------------------------- DOCX
Text docx_text(Element& p, Notes* notes) {
    Text out;
    for (const Element* e : all_elements(p)) {
        const TextView tag = e->name();
        if (tag == U"t") {
            out += e->text;
        } else if (tag == U"tab") {
            out += U' ';
        } else if (tag == U"br" || tag == U"cr") {
            const TextView type = e->get_or(word(U"type"));
            if (type != U"page" && type != U"column") out += U'\n';
        } else if (tag == U"noBreakHyphen") {
            out += U'-';
        } else if ((tag == U"footnoteReference" || tag == U"endnoteReference") && notes) {
            out += notes->ref(Text(tag.substr(0, tag.size() - 9)) + U" " + Text(e->get_or(word(U"id"))));
        }
    }
    return out;
}

int docx_level(const Element& p, const std::map<Text, Text>& styles) {
    static const Regex heading("(?:heading|заголовок|titre|überschrift)[" DORLI_RE_S "]*(" DORLI_RE_D ")");
    const Element* properties = find(&p, word(U"pPr"));
    int level = 0;
    if (const Element* style = find(properties, word(U"pStyle"))) {
        const Text id(style->get_or(word(U"val")));
        const auto known = styles.find(id);
        const Text name = known == styles.end() ? lower(id) : known->second;
        const Text spaced = replace_all(name, U"_", U" ");
        if (const auto m = heading.match(spaced)) {
            level = digit_value((*m)[1][0]);
        } else if (name == U"title" || name == U"название" || name == U"заголовок") {
            level = 1;
        }
    }
    const Element* outline = find(properties, word(U"outlineLvl"));
    if (!level && outline) level = number(outline->get_or(word(U"val"))).value_or(-1) + 1;
    return level;
}

// ---------------------------------------------------------------- ODT
Text odt_text(const Element& e, Notes* notes);

void add_odt_text(const Element& e, Text& out, Notes* notes) {
    const TextView tag = e.name();
    static constexpr TextView hidden[] = {U"note-body", U"frame", U"annotation", U"tracked-changes", U"bookmark-ref"};
    bool inside = std::find(std::begin(hidden), std::end(hidden), tag) == std::end(hidden);
    if (tag == U"s") {
        const auto count = number(e.get_or(odt(U"c"), U"1"));
        out.append(static_cast<std::size_t>(std::clamp(count.value_or(1), 0, 100)), U' ');
    } else if (tag == U"tab") {
        out += U' ';
    } else if (tag == U"line-break") {
        out += U'\n';
    } else if (tag == U"note" && notes) {
        const Text key = decimal(notes->count());
        std::vector<Text> paragraphs;
        if (Element* body = child(&e, U"note-body")) {
            for (const Element* p : all_with(*body, odt(U"p"))) paragraphs.push_back(odt_text(*p, nullptr));
        }
        notes->text[key] = std::move(paragraphs);
        out += notes->ref(key);
        inside = false;
    }
    if (inside) {
        if (tag != U"s" && tag != U"tab" && tag != U"line-break") out += e.text;
        for (const Element* c : e.children) add_odt_text(*c, out, notes);
    }
    out += e.tail;
}

Text odt_text(const Element& e, Notes* notes) {
    Text out;
    if (e.name() != U"s" && e.name() != U"tab" && e.name() != U"line-break") out = e.text;
    for (const Element* c : e.children) add_odt_text(*c, out, notes);
    return out;
}

void add_odt_blocks(const Element& parent, std::vector<Item>& items, Notes& notes) {
    static constexpr TextView inner[] = {U"list",       U"list-item",         U"section",    U"table",
                                         U"table-cell", U"table-header-rows", U"table-rows", U"list-header"};
    for (const Element* e : parent.children) {
        const TextView tag = e->name();
        if (tag == U"h") {
            const int level = number(e->get_or(odt(U"outline-level"), U"1")).value_or(1);
            Text text = odt_text(*e, &notes);
            std::replace(text.begin(), text.end(), U'\n', U' ');
            if (!is_blank(text)) items.push_back(item(Kind::heading, text, level));
        } else if (tag == U"p") {
            add_paragraph(items, odt_text(*e, &notes), Kind::paragraph, false);
        } else if (tag == U"table-row") {
            std::vector<Text> cells;
            for (const Element* cell : children(e, U"table-cell")) cells.push_back(clean(odt_text(*cell, &notes)));
            add_row(items, std::move(cells));
        } else if (std::find(std::begin(inner), std::end(inner), tag) != std::end(inner)) {
            add_odt_blocks(*e, items, notes);
        }
    }
}

}  // namespace

RawBook load_docx(Zip& zip) {
    const Xml document(zip.read(U"word/document.xml"));
    std::map<Text, Text> styles;
    if (const auto xml = optional_part(zip, U"word/styles.xml")) {
        for (const Element* style : all_with(xml->root(), word(U"style"))) {
            const Text id(style->get_or(word(U"styleId")));
            const Element* name = find(style, word(U"name"));
            styles[id] = lower(name ? name->get_or(word(U"val")) : TextView(id));
        }
    }
    RawBook book("docx");
    if (const auto xml = optional_part(zip, U"docProps/core.xml")) {
        for (const Element* e : xml->root().children) {
            if (e->text.empty()) continue;
            if (e->name() == U"title") book.title = e->text;
            if (e->name() == U"creator") book.author = e->text;
        }
    }
    std::vector<Item> items;
    Notes notes(book.marks);
    if (const Element* body = find(&document.root(), word(U"body"))) {
        for (Element* e : body->children) {
            if (e->name() == U"p") {
                const int level = docx_level(*e, styles);
                Text text = docx_text(*e, &notes);
                if (is_blank(text)) continue;
                if (level) {
                    std::replace(text.begin(), text.end(), U'\n', U' ');
                    items.push_back(item(Kind::heading, text, level));
                } else {
                    add_paragraph(items, text, Kind::paragraph, true);
                }
            } else if (e->name() == U"tbl") {
                for (Element* row : all_with(*e, word(U"tr"))) {
                    std::vector<Text> cells;
                    for (Element* cell : all_with(*row, word(U"tc"))) {
                        std::vector<Text> texts;
                        for (Element* p : all_with(*cell, word(U"p"))) texts.push_back(clean(docx_text(*p, &notes)));
                        cells.emplace_back(strip(join(texts, U" ")));
                    }
                    add_row(items, std::move(cells));
                }
            }
        }
    }
    book.chapters = to_chapters(items, heading_levels(items).split);
    for (const TextView kind : {TextView(U"footnote"), TextView(U"endnote")}) {
        const auto xml = optional_part(zip, U"word/" + Text(kind) + U"s.xml");
        if (!xml) continue;
        for (Element* note : all_with(xml->root(), word(kind))) {
            std::vector<Text> paragraphs;
            for (Element* p : all_with(*note, word(U"p"))) paragraphs.push_back(docx_text(*p, nullptr));
            notes.text[Text(kind) + U" " + Text(note->get_or(word(U"id")))] = std::move(paragraphs);
        }
    }
    notes.add_chapter(book);
    return book;
}

RawBook load_odt(Zip& zip) {
    const Xml content(zip.read(U"content.xml"));
    RawBook book("odt");
    if (const auto xml = optional_part(zip, U"meta.xml")) {
        for (const Element* e : all_elements(xml->root())) {
            if (e->text.empty()) continue;
            if (e->name() == U"title") book.title = e->text;
            if (e->name() == U"initial-creator" && book.author.empty()) book.author = e->text;
        }
    }
    const std::vector<Element*> all = all_elements(content.root());
    const auto text = std::find_if(all.begin(), all.end(), [](const Element* e) {
        return e->name() == U"text" && e->tag.starts_with(office_space);
    });
    if (text == all.end()) throw BookError("no text in the document");
    std::vector<Item> items;
    Notes notes(book.marks);
    add_odt_blocks(**text, items, notes);
    book.chapters = to_chapters(items, heading_levels(items).split);
    notes.add_chapter(book);
    return book;
}

}  // namespace dorli::parsing
