// Markdown.
#include <algorithm>

#include "parsing.h"
#include "regex.h"

namespace dorli::parsing {

namespace {

const Regex& image() {
    static const Regex re(R"(!\[[^\]]*\]\([^)]*\)|!\[[^\]]*\]\[[^\]]*\])");
    return re;
}

std::string all_of_line(std::string_view pattern) { return "^(?:" + std::string(pattern) + ")$"; }

// Is it the first or the last line of a block of code?
bool is_fence(TextView line) { return line.starts_with(U"```") || line.starts_with(U"~~~"); }

// Takes the footnotes ("[^1]: text") out of the lines and marks the references to them.
std::vector<Text> take_notes(const std::vector<Text>& lines, Notes& notes) {
    static const Regex note("^\\[\\^([^\\]" DORLI_RE_S "]+)\\]:[" DORLI_RE_S "]*(.*)$");
    static const Regex reference("\\[\\^([^\\]" DORLI_RE_S "]+)\\]");
    std::vector<Text> out;
    std::vector<Text>* cur = nullptr;
    bool fence = false, blank = true;
    for (const Text& l : lines) {
        if (is_fence(lstrip(l))) {
            fence = !fence;
            cur = nullptr;
        }
        const TextView s = strip(l);
        const auto m = fence ? std::nullopt : note.match(l);
        if (m) {
            cur = &notes.text[Text((*m)[1])];
            cur->emplace_back((*m)[2]);
        } else if (cur && !s.empty() && (l[0] == U' ' || l[0] == U'\t' || !blank)) {
            if (blank) {
                cur->emplace_back(s);
            } else {
                cur->back() += U' ';
                cur->back() += s;
            }
        } else if (!s.empty() || !cur) {
            cur = nullptr;
            out.push_back(l);
        }
        blank = s.empty();
    }
    for (Text& l : out) {
        l = reference.replace(l, [&](const Match& m) {
            const Text key(m[1]);
            return notes.text.contains(key) ? notes.ref(key, key) : Text(m[0]);
        });
    }
    return out;
}

const Regex& address_line() {       // [name]: address "title"
    static const Regex re("^ {0,3}\\[([^\\]^][^\\]]*)\\]:[" DORLI_RE_S "]*[^" DORLI_RE_S "]+(?:[" DORLI_RE_S
                          "]+[\"'(].*)?[" DORLI_RE_S "]*$");
    return re;
}

class Reader {
public:
    explicit Reader(std::vector<Text> lines) : lines_(std::move(lines)) {
        for (const Text& l : lines_) {
            if (const auto m = address_line().match(l)) names_.insert(lower((*m)[1]));
        }
    }

    std::vector<Item> items() {
        for (const Text& l : lines_) line(l);
        flush();
        return std::move(items_);
    }

    Text inner(TextView s) const { return markdown_line(s, names_); }

private:
    void line(const Text& l) {
        static const Regex title("^(#{1,6})[" DORLI_RE_S "]+(.*?)[" DORLI_RE_S "]*#*[" DORLI_RE_S "]*$");
        static const Regex underline("^(?:=+|-+)$");
        static const Regex rule("^([-*_])(?:[" DORLI_RE_S "]*\\1){2,}$");
        static const Regex list("^[" DORLI_RE_S "]*([-*+]|" DORLI_RE_D "{1,3}[.)])[" DORLI_RE_S "]+(.*)$");
        static const Regex row("^\\|.*\\|$");
        static const Regex row_rule("^\\|[:|" DORLI_RE_S "-]+\\|$");
        static const Regex only_image(all_of_line(R"(!\[[^\]]*\]\([^)]*\)|!\[[^\]]*\]\[[^\]]*\])"));
        const TextView s = strip(l);
        if (!fence_.empty()) {
            if (s.starts_with(fence_)) {
                fence_.clear();
                items_.push_back(item(Kind::gap, {}));
            } else {
                items_.push_back(item(Kind::verse, U"    " + Text(rstrip(l))));
            }
            return;
        }
        if (is_fence(s)) {
            flush();
            fence_ = s.substr(0, 3);
            items_.push_back(item(Kind::gap, {}));
            return;
        }
        if (const auto m = title.match(s)) {
            flush();
            items_.push_back(item(Kind::heading, inner((*m)[2]), static_cast<int>((*m)[1].size())));
            return;
        }
        if (paragraph_.size() == 1 && underline.match(s)) {
            const Text t = std::move(paragraph_[0]);
            paragraph_.clear();
            flush();
            items_.push_back(item(Kind::heading, inner(t), s[0] == U'=' ? 1 : 2));
            return;
        }
        if (rule.match(s)) {
            flush();
            items_.push_back(item(Kind::separator, {}));
            return;
        }
        if (s.empty()) return flush();
        if (s[0] == U'>') {
            if (!paragraph_.empty()) flush();
            quote_.emplace_back(strip(s.substr(std::min(s.find_first_not_of(U'>'), s.size()))));
            return;
        }
        if (const auto m = list.match(l)) {
            flush();
            const TextView sign = (*m)[1];
            paragraph_.push_back((sign.size() == 1 ? Text(U"\u2022") : Text(sign)) + U" " + Text((*m)[2]));
            return;
        }
        if (row.match(s)) {
            flush();
            if (!row_rule.match(s)) table_row(s);
            return;
        }
        if (only_image.match(s) || (paragraph_.empty() && address_line().match(l))) return;
        paragraph_.push_back(l);
    }

    void table_row(TextView s) {
        std::vector<Text> cells;
        const TextView inside = strip(s, U"|");
        for (std::size_t from = 0; from <= inside.size();) {
            const std::size_t to = std::min(inside.find(U'|', from), inside.size());
            const TextView cell = strip(inside.substr(from, to - from));
            if (!cell.empty()) cells.emplace_back(cell);
            from = to + 1;
        }
        items_.push_back(item(Kind::paragraph, inner(join(cells, U" | "))));
    }

    void flush() {
        if (!paragraph_.empty()) {
            for (Text& l : paragraph_) l = Text(strip(l));
            items_.push_back(item(Kind::paragraph, inner(join(paragraph_, U" "))));
            paragraph_.clear();
        }
        if (!quote_.empty()) {
            items_.push_back(item(Kind::quote, inner(join(quote_, U" "))));
            quote_.clear();
        }
    }

    std::vector<Text> lines_;
    std::set<Text> names_;
    std::vector<Item> items_;
    std::vector<Text> paragraph_;
    std::vector<Text> quote_;
    Text fence_;
};

}  // namespace

Text markdown_line(TextView line, const std::set<Text>& names) {
    // what is taken literally: `code` and characters after a backslash
    static const Regex literal(R"(\\([!-/:-@\[-`{-~])|(?<!`)(`+)(?!`)(.+?)(?<!`)\2(?!`))");
    static const Regex link(R"(\[([^\]]+)\]\([^)]*\)|\[([^\]]+)\]\[([^\]]*)\])");
    static const Regex line_end("<br[" DORLI_RE_S "]*/?>", "i");
    static const Regex address("<((?:https?|ftp|mailto):[^<>" DORLI_RE_S "]+|[^<>@" DORLI_RE_S "]+@[^<>@" DORLI_RE_S "]+)>");
    static const Regex tag(R"(</?[A-Za-z][^<>]*>|<!--.*?-->|<[!?][^<>]*>)");
    static const Regex emphasis[] = {
        Regex(R"(\*\*(.+?)\*\*)"),
        Regex(R"(__(.+?)__)"),
        Regex("(?<![*" DORLI_RE_W "])\\*(?![" DORLI_RE_S "])(.+?)(?<![" DORLI_RE_S "])\\*(?![*" DORLI_RE_W "])"),
        Regex("(?<![" DORLI_RE_W "])_(?![" DORLI_RE_S "])(.+?)(?<![" DORLI_RE_S "])_(?![" DORLI_RE_W "])"),
        Regex(R"(~~(.+?)~~)")};
    static constexpr char32_t open = 0xFDD0, close = 0xFDD1;       // around the number of a kept piece
    std::vector<Text> kept;
    Text s = literal.replace(line, [&](const Match& m) {
        const TextView code = strip(m[3]);
        kept.emplace_back(m.has(1) ? m[1] : code.empty() ? TextView(U" ") : code);
        return Text(1, open) + decimal(kept.size() - 1) + Text(1, close);
    });
    s = link.replace(image().replace(s, U""), [&](const Match& m) {
        if (m.has(1)) return Text(m[1]);
        return names.contains(lower(m[3].empty() ? m[2] : m[3])) ? Text(m[2]) : Text(m[0]);
    });
    s = line_end.replace(s, U" ");
    s = tag.replace(address.replace(s, [](const Match& m) { return Text(m[1]); }), U"");
    for (const Regex& re : emphasis) s = re.replace(s, [](const Match& m) { return Text(m[1]); });
    static const Regex piece("\\x{fdd0}(" DORLI_RE_D "+)\\x{fdd1}");
    return piece.replace(unescape_html(s), [&](const Match& m) {
        std::size_t n = 0;
        for (const char32_t c : m[1]) n = std::min<std::size_t>(n * 10 + static_cast<std::size_t>(digit_value(c)), kept.size());
        return n < kept.size() ? kept[n] : Text();
    });
}

RawBook load_markdown(TextView text) {
    RawBook book("md");
    Notes notes(book.marks);
    Reader reader(take_notes(split_lines(text), notes));
    std::vector<Item> items = reader.items();
    const Levels levels = heading_levels(items);
    if (levels.alone) {
        const auto title = std::find_if(items.begin(), items.end(), [&](const Item& it) {
            return it.kind == Kind::heading && it.level == levels.alone;
        });
        book.title = unmark(title->text);
        items.erase(title);
    }
    book.chapters = to_chapters(items, levels.split);
    for (auto& [key, paragraphs] : notes.text) {
        for (Text& p : paragraphs) p = reader.inner(p);
    }
    notes.add_chapter(book, true);
    return book;
}

}  // namespace dorli::parsing
