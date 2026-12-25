// Plain text: chapters, paragraphs and verse are guessed from the look of the lines.
#include <algorithm>

#include "parsing.h"
#include "regex.h"

namespace dorli::parsing {

namespace {

bool is_heading(TextView line) {
    static const Regex chapter(
        "^(?:(?:глава|часть|книга|том|раздел|пролог|эпилог|предисловие|послесловие|введение|"
        "заключение|chapter|part|book|volume|prologue|epilogue|preface|foreword|introduction|"
        "afterword|chapitre|partie|livre|épilogue|préface)(?![" DORLI_RE_W "]).{0,60}"
        "|[IVXLC]{1,7}\\.?|" DORLI_RE_D "{1,3}\\.?|[IVXLC]{1,7}\\.[" DORLI_RE_S "].{1,50}"
        "|" DORLI_RE_D "{1,3}\\.[" DORLI_RE_S "]+[A-ZА-ЯЁ].{0,50})$",
        "i");
    const TextView s = strip(line);
    if (s.empty() || s.size() > 70) return false;
    if (chapter.match(s)) return true;
    // a short line in capitals on its own: "ВЫСТРЕЛ", "PART ONE"
    std::size_t letters = 0;
    for (const char32_t c : s) {
        if (!is_alpha(c)) continue;
        if (!is_upper(c)) return false;
        ++letters;
    }
    return letters >= 3 && s.size() <= 50 && !s.ends_with(U',') && !s.ends_with(U';');
}

// Leaves only the book between the notes of Project Gutenberg.
void strip_gutenberg(std::vector<Text>& lines) {
    std::optional<std::size_t> start, end;
    for (std::size_t i = 0; i < lines.size() && !end; ++i) {
        if (!lines[i].starts_with(U"***")) continue;
        const Text u = upper(lines[i]);
        if (u.find(U"GUTENBERG") == u.npos) continue;
        if (!start && u.starts_with(U"*** START OF")) {
            start = i + 1;
        } else if (u.starts_with(U"*** END OF")) {
            end = i;
        }
    }
    if (!start) return;
    if (end) lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(std::max(*start, *end)), lines.end());
    lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(*start));
}

// Joins hard-wrapped lines; a word broken at a hyphen ("по-\nобыкновенному") is joined without a space.
Text join_lines(const std::vector<Text>& lines) {
    Text out;
    for (const Text& line : lines) {
        const TextView l = strip(line);
        const std::size_t n = out.size();
        const bool broken = n > 1 && out[n - 1] == U'-' && is_alpha(out[n - 2]) && !l.empty() && is_alpha(l[0]) && is_lower(l[0]);
        if (n && !broken) out += U' ';
        out += l;
    }
    return out;
}

// What the look of the whole text tells.
struct Look {
    std::size_t width = 0;          // of most of the lines
    bool wrapped = false;           // paragraphs take several lines
    bool indented = false;          // and begin with an indent
};

Look look_of(const std::vector<Text>& lines) {
    std::vector<std::size_t> sizes;
    std::size_t indents = 0;
    for (const Text& l : lines) {
        if (is_blank(l)) continue;
        sizes.push_back(l.size());
        indents += l[0] == U' ';
    }
    if (sizes.empty()) return {};
    std::sort(sizes.begin(), sizes.end());
    const double count = static_cast<double>(sizes.size());
    Look look;
    look.width = sizes[static_cast<std::size_t>(count * 0.9)];
    const auto is_long = [&](std::size_t n) { return static_cast<double>(n) >= 0.8 * static_cast<double>(look.width); };
    const auto many = static_cast<double>(std::count_if(sizes.begin(), sizes.end(), is_long));
    look.wrapped = look.width <= 110 && many / count >= 0.3 && sizes.size() > 5;
    const double share = static_cast<double>(indents) / count;
    look.indented = look.wrapped && share >= 0.03 && share <= 0.6;
    return look;
}

}  // namespace

RawBook load_text(TextView text) {
    std::vector<Text> lines = split_lines(text);
    strip_gutenberg(lines);
    for (Text& l : lines) l = expand_tabs(rstrip(l), 4);
    const Look look = look_of(lines);
    RawBook book("txt");
    book.chapters.emplace_back();
    const auto blocks = [&]() -> std::vector<RawBlock>& { return book.chapters.back().blocks; };
    const auto titled = [&] { return !book.chapters.back().title.value_or(Text()).empty(); };

    std::vector<std::vector<Text>> groups(1);       // of lines, with blank lines between them
    for (Text& l : lines) {
        if (!is_blank(l)) {
            groups.back().push_back(std::move(l));
        } else if (!groups.back().empty()) {
            groups.emplace_back();
        }
    }
    if (groups.back().empty()) groups.pop_back();

    for (const std::vector<Text>& g : groups) {
        if (g.size() == 1 && is_heading(g[0])) {
            Text title = clean(g[0]);
            if (!blocks().empty()) {
                book.chapters.push_back({std::move(title), {}});
            } else if (titled()) {
                add(blocks(), Kind::heading, title);        // "STORY" and then "Chapter I"
            } else {
                book.chapters.back().title = std::move(title);
            }
            continue;
        }
        if (g.size() == 1 && is_separator(g[0])) {
            add(blocks(), Kind::separator, {});
            continue;
        }
        if (!look.wrapped) {
            for (std::size_t i = 0; i < g.size(); ++i) {
                if (is_separator(g[i])) {
                    add(blocks(), Kind::separator, {});
                } else if (i == 0 && g.size() > 1 && is_heading(g[i])) {
                    if (!blocks().empty() || titled()) book.chapters.emplace_back();
                    book.chapters.back().title = clean(g[i]);
                } else {
                    add(blocks(), Kind::paragraph, g[i]);
                }
            }
            continue;
        }
        std::size_t longest = 0;
        for (const Text& l : g) longest = std::max(longest, l.size());
        if (g.size() >= 2 && !look.indented && static_cast<double>(longest) < 0.7 * static_cast<double>(look.width)) {
            add(blocks(), Kind::gap, {});                   // several short lines are verse
            for (const Text& l : g) add(blocks(), Kind::verse, U"    " + Text(strip(l)));
            add(blocks(), Kind::gap, {});
            continue;
        }
        std::vector<Text> paragraph;
        for (const Text& l : g) {
            if (look.indented && l[0] == U' ' && !paragraph.empty()) {
                add(blocks(), Kind::paragraph, join_lines(paragraph));
                paragraph.clear();
            }
            paragraph.push_back(l);
        }
        add(blocks(), Kind::paragraph, join_lines(paragraph));
    }
    return book;
}

}  // namespace dorli::parsing
