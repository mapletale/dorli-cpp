// HTML pages, alone and inside EPUB.
#include <algorithm>
#include <iterator>

#include "html_parser.h"
#include "parsing.h"

namespace dorli::parsing {

namespace {

template <std::size_t n>
bool one_of(TextView tag, const TextView (&tags)[n]) {
    return std::find(std::begin(tags), std::end(tags), tag) != std::end(tags);
}

bool is_block(TextView tag) {
    static constexpr TextView tags[] = {
        U"p",     U"div",   U"li",     U"dd",     U"dt",  U"blockquote", U"section",    U"article", U"aside",  U"header",
        U"footer", U"figure", U"figcaption", U"table", U"tr", U"td",     U"th",         U"ul",      U"ol",     U"dl",
        U"body",  U"nav",   U"main",   U"center", U"address", U"caption", U"hgroup",    U"h1",      U"h2",     U"h3",
        U"h4",    U"h5",    U"h6",     U"pre",    U"hr",  U"tbody",      U"thead",      U"tfoot"};
    return one_of(tag, tags);
}

bool is_skipped(TextView tag) {
    static constexpr TextView tags[] = {
        U"script", U"style",  U"head",     U"title",    U"svg",    U"math",   U"object", U"video", U"audio",
        U"iframe", U"noscript", U"template", U"button", U"select", U"map",    U"canvas"};
    return one_of(tag, tags);
}

int heading_level(TextView tag) {
    return tag.size() == 2 && tag[0] == U'h' && tag[1] >= U'1' && tag[1] <= U'6' ? static_cast<int>(tag[1] - U'0') : 0;
}

// Signs around the number of a footnote, until the page is finished.
constexpr char32_t raised = 0, lowered = 1;

// Where a link leads: a file and an id inside the book, the address of a site, or nowhere.
std::optional<Key> link_key(TextView href, TextView page) {
    if (is_address(href)) return Key{true, {}, Text(href)};
    const std::size_t hash = href.find(U'#');
    const TextView path = href.substr(0, hash);
    if (path.find(U':') != path.npos) return std::nullopt;
    return Key{false, path.empty() ? Text(page) : path_normal(path_join(path_dir(page), unquote(path))),
               hash == href.npos ? Text() : unquote(href.substr(hash + 1))};
}

// HTML -> blocks. Headings keep their level so that chapters can be split; ids are kept to match the links of
// the table of contents.
class Blocks final : public HtmlParser {
public:
    Blocks(Marks& marks, const Text& path) : marks_(marks), path_(path) {}

    std::vector<Item> items() {
        flush();
        if (!items_.empty()) items_[0].ids.insert(items_[0].ids.begin(), Text());       // a link to the page itself
        std::vector<Item> out;
        out.reserve(items_.size());
        for (Item& it : items_) {
            it.text = with_notes(it.text);
            Text here;
            for (const Text& id : it.ids) here += marks_.target(Key{false, path_, id});
            std::erase_if(it.ids, [](const Text& id) { return id.empty(); });
            if (!is_blank(it.text)) {
                it.text.insert(it.text.size() - lstrip(it.text).size(), here);
            } else if (!here.empty()) {
                out.push_back({Item::Type::ids, Kind::paragraph, here, 0, {}});
            }
            out.push_back(std::move(it));
        }
        return out;
    }

protected:
    void start_tag(const Text& tag, const std::vector<Attribute>& attributes) override {
        if (skip_) {
            if (is_skipped(tag)) ++skip_;
            return;
        }
        if (is_skipped(tag)) {
            skip_ = 1;
            return;
        }
        const Text id(attribute(attributes, U"id")), name(attribute(attributes, U"name"));
        if (!id.empty()) ids_.push_back(id);
        if (!name.empty() && tag == U"a") ids_.push_back(name);
        const TextView to = attribute(attributes, U"href");
        if (tag == U"a" && !to.empty()) {
            end_link();
            link_ = marks_.link(link_key(to, path_));
            const Text kind = Text(attribute(attributes, U"epub:type")) + Text(attribute(attributes, U"role"));
            if (kind.find(U"noteref") != kind.npos) {
                is_note_ = true;
                parts_.emplace_back(1, raised);
            }
        }
        if (tag == U"br") {
            parts_.push_back(U"\n");
        } else if (tag == U"hr") {
            flush();
            items_.push_back(item(Kind::separator, {}));
        } else if (is_block(tag)) {
            flush();
            start_block(tag);
        } else if (tag == U"sup") {
            ++sup_;
            parts_.emplace_back(1, raised);
        }
    }

    void end_tag(const Text& tag) override {
        if (skip_) {
            if (is_skipped(tag)) --skip_;
            return;
        }
        if (tag == U"a") {
            end_link();
        } else if (is_block(tag)) {
            flush();
            if (heading_level(tag)) {
                head_ = 0;
            } else if (tag == U"blockquote") {
                quote_ = std::max(0, quote_ - 1);
            } else if (tag == U"pre") {
                pre_ = std::max(0, pre_ - 1);
            } else if ((tag == U"ul" || tag == U"ol") && !lists_.empty()) {
                lists_.pop_back();
            }
        } else if (tag == U"sup" && sup_) {
            --sup_;
            parts_.emplace_back(1, lowered);
        }
    }

    void empty_tag(const Text& tag, const std::vector<Attribute>& attributes) override {
        // <title/> and <script src="x"/> have nothing inside. Dornix Library 0.9 skips the rest of the page after them.
        if (is_skipped(tag)) return;
        start_tag(tag, attributes);
        if (tag == U"a") end_link();
    }

    void characters(Text text) override {
        if (skip_) return;
        if (!pre_) std::replace(text.begin(), text.end(), U'\n', U' ');
        if (!link_.empty() && !is_blank(text)) {
            text.insert(text.size() - lstrip(text).size(), link_);
            link_.clear();
            linked_ = true;
        }
        parts_.push_back(std::move(text));
    }

private:
    void start_block(const Text& tag) {
        if (const int level = heading_level(tag)) {
            head_ = level;
        } else if (tag == U"blockquote") {
            ++quote_;
        } else if (tag == U"pre") {
            ++pre_;
        } else if (tag == U"ul" || tag == U"ol") {
            lists_.emplace_back(tag == U"ol", 0);
        } else if (tag == U"li") {
            if (!lists_.empty()) ++lists_.back().second;
            const bool numbered = !lists_.empty() && lists_.back().first;
            parts_.push_back(numbered ? decimal(lists_.back().second) + U". " : Text(U"\u2022 "));
        }
    }

    void end_link() {
        if (linked_) {
            std::size_t i = parts_.size();
            while (i && is_blank(parts_[i - 1])) --i;
            if (i) parts_[i - 1].insert(rstrip(parts_[i - 1]).size(), 1, end_mark);
        }
        if (is_note_) parts_.emplace_back(1, lowered);
        link_.clear();
        linked_ = is_note_ = false;
    }

    void push(Kind kind, Text text, int level = 0) {
        items_.push_back({Item::Type::block, kind, std::move(text), level, std::exchange(ids_, {})});
    }

    void push_ids() {
        if (!ids_.empty()) items_.push_back({Item::Type::ids, Kind::paragraph, {}, 0, std::exchange(ids_, {})});
    }

    void flush() {
        Text text = join(parts_, U"");
        parts_.clear();
        if (pre_) {
            for (Text& line : split_lines(text)) push(Kind::verse, std::move(line));
            return;
        }
        if (head_) {
            std::replace(text.begin(), text.end(), U'\n', U' ');
            text = clean(text);
            if (text.empty()) return push_ids();
            return push(Kind::heading, std::move(text), head_);
        }
        std::vector<Text> lines;
        for (const Text& line : split_lines(text)) {
            Text ready = clean(line);
            if (!ready.empty()) lines.push_back(std::move(ready));
        }
        if (lines.empty()) return push_ids();
        if (lines.size() == 1) return push(quote_ ? Kind::quote : Kind::paragraph, std::move(lines[0]));
        if (!items_.empty() && items_.back().type == Item::Type::block && items_.back().kind == Kind::verse) {
            items_.push_back(item(Kind::gap, {}));
        }
        for (const Text& line : lines) push(Kind::verse, (quote_ ? U"    " : U"  ") + line);
        items_.push_back(item(Kind::gap, {}));
    }

    // Raised numbers of footnotes become [1], other raised texts stay as they are.
    static Text with_notes(const Text& text) {
        static constexpr TextView signs(U"\0\1", 2);
        if (text.find_first_of(signs) == text.npos) return text;
        Text out;
        for (std::size_t i = 0; i < text.size();) {
            if (text[i] == raised) {
                const std::size_t end = text.find_first_of(signs, i + 1);
                if (end != text.npos && text[end] == lowered) {
                    const Text inside = text.substr(i + 1, end - i - 1);
                    out += is_note_number(inside) ? bracket(inside) : inside;
                    i = end + 1;
                    continue;
                }
            } else if (text[i] != lowered) {
                out += text[i];
            }
            ++i;
        }
        return out;
    }

    static bool is_note_number(TextView text) {
        const Text bare = unmark(text);
        TextView s = strip(bare);
        if (s.starts_with(U'[') || s.starts_with(U'(')) s.remove_prefix(1);
        if (s.ends_with(U']') || s.ends_with(U')')) s.remove_suffix(1);
        return !s.empty() && s.size() <= 4 && std::all_of(s.begin(), s.end(), is_word_char);
    }

    Marks& marks_;
    Text path_;                 // of this page in the book: links are relative to it
    Text link_;                 // the mark of a link whose text has not started yet
    bool linked_ = false;
    bool is_note_ = false;
    std::vector<Item> items_;
    std::vector<Text> parts_;
    std::vector<Text> ids_;
    std::vector<std::pair<bool, std::size_t>> lists_;       // numbered or not, the number of the item
    int skip_ = 0, quote_ = 0, pre_ = 0, sup_ = 0;
    int head_ = 0;              // the level while inside <hN>
};

}  // namespace

std::vector<Item> html_items(TextView page, Marks& marks, const Text& path) {
    Blocks blocks(marks, path);
    blocks.parse(page);
    return blocks.items();
}

RawBook load_html(TextView text) {
    RawBook book("html");
    const std::size_t open = find_ascii(text, "<title");
    const std::size_t from = open == text.npos ? open : text.find(U'>', open);
    const std::size_t to = from == text.npos ? from : find_ascii(text, "</title>", from);
    if (to != text.npos) book.title = unescape_html(clean(text.substr(from + 1, to - from - 1)));
    const std::vector<Item> items = html_items(text, book.marks);
    book.chapters = to_chapters(items, heading_levels(items).split);
    return book;
}

}  // namespace dorli::parsing
