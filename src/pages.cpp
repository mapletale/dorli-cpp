#include "pages.h"

#include <algorithm>

#include "unicode.h"

namespace dorli {

namespace {

constexpr int indent = 2;               // of the first line of a paragraph
constexpr int quote_indent = 4;         // of quotes and epigraphs
constexpr int loosest = 4;              // columns between words; a line that needs more stays ragged

// Characters that take one column and are never joined with others: nearly all the text of nearly all the books.
bool is_plain(char32_t c) {
    return (c >= 0x20 && c < 0x7F) || (c >= 0x410 && c <= 0x451) || (c >= 0xA0 && c < 0x300 && c != 0xA9 && c != 0xAD && c != 0xAE) ||
           (c >= 0x2010 && c <= 0x2027);
}

bool is_plain(TextView text) {
    return std::all_of(text.begin(), text.end(), [](char32_t c) { return is_plain(c); });
}

// The columns of each character that begins a cluster; -1 for the others.
std::vector<int> cells_of(TextView text) {
    std::vector<int> out(text.size(), 1);
    // A plain character can still be a part of a cluster when the one beside it is not plain.
    for (std::size_t i = 0; i < text.size();) {
        if (is_plain(text[i]) && (i + 1 == text.size() || is_plain(text[i + 1]))) {
            ++i;
            continue;
        }
        std::size_t end = i + 1;
        while (end < text.size() && !(is_plain(text[end]) && is_plain(text[end - 1]))) ++end;
        const std::string bytes = printable(to_utf8(text.substr(i, end - i)));
        for (std::size_t at = 0; at < bytes.size();) {
            const std::size_t next = next_char(bytes, at);
            out[i] = char_width(std::string_view(bytes).substr(at, next - at));
            std::size_t p = at + decode(bytes, at).size;
            for (++i; p < next; p += decode(bytes, p).size) out[i++] = -1;
            at = next;
        }
    }
    return out;
}

bool can_break(char32_t c) { return is_space(c) && c != 0xA0 && c != 0x202F; }

}  // namespace

int columns_of(TextView text) {
    return is_plain(text) ? static_cast<int>(text.size()) : text_width(printable(to_utf8(text)));
}

std::vector<std::pair<int, int>> wrap_lines(TextView text, int first, int rest) {
    std::vector<std::pair<int, int>> out;
    const std::size_t n = text.size();
    const std::vector<int> cells = is_plain(text) ? std::vector<int>() : cells_of(text);
    const auto width_at = [&](std::size_t i) { return cells.empty() ? 1 : cells[i]; };
    std::size_t at = 0;
    for (int width = std::max(1, first);; width = std::max(1, rest)) {
        while (at < n && is_space(text[at])) ++at;
        if (at >= n) return out;
        std::size_t stop = at;
        for (int used = 0; stop < n; ++stop) {
            const int w = width_at(stop);
            if (w > 0 && used + w > width && stop > at) break;
            used += std::max(0, w);
        }
        std::size_t end = stop;
        if (stop < n) {
            while (end > at && !can_break(text[end])) --end;
            if (end == at) end = stop;          // no space: the word is cut
        }
        const std::size_t next = end;
        while (end > at && is_space(text[end - 1])) --end;
        out.emplace_back(static_cast<int>(at), static_cast<int>(end));
        at = next;
    }
}

std::vector<PageLine::Word> PageLine::words() const {
    std::vector<Word> out;
    const auto at = [&](int i) { return source[static_cast<std::size_t>(i)]; };
    const auto piece = [&](int a, int b) { return source.substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a)); };
    int column = x, letters = 0;
    for (int i = start; i < end;) {
        int j = i;
        const bool space = can_break(at(i));
        while (j < end && can_break(at(j)) == space) ++j;
        const int width = columns_of(piece(i, j));
        if (!space) {
            out.push_back({column, i, piece(i, j)});
            letters += width;
        }
        column += width;
        i = j;
    }
    const int gaps = static_cast<int>(out.size()) - 1, spaces = fill - letters;
    if (!fill || gaps <= 0 || spaces < gaps || spaces > gaps * loosest) return out;
    column = x;
    for (int i = 0; i <= gaps; ++i) {
        Word& w = out[static_cast<std::size_t>(i)];
        w.x = column;
        column += columns_of(w.text) + spaces / gaps + (i < spaces % gaps);
    }
    return out;
}

std::vector<PageLine> lay_out(const Book& book, const BookText& text, TextView author, TextView title, int width, bool justify) {
    static constexpr TextView stars = U"*   *   *";
    width = std::max(10, width);
    std::vector<PageLine> out;
    const auto blank = [&](int chapter, int block, int after = 0) {
        out.push_back({{}, after, after, LineKind::blank, chapter, block});
    };
    const auto blank_before = [&](int chapter, int block) {
        if (!out.empty() && out.back().kind != LineKind::blank) blank(chapter, block);
    };
    const auto centered = [&](TextView t, LineKind kind, int chapter, int block, int room) {
        for (const auto& [a, b] : wrap_lines(t, room, room)) {
            const int used = columns_of(t.substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a)));
            out.push_back({t, a, b, kind, chapter, block, std::max(0, (width - used) / 2)});
        }
    };
    if (!author.empty()) {
        centered(author, LineKind::quote, title_page, 0, width);
        blank(title_page, 0, static_cast<int>(author.size()));
    }
    centered(title, LineKind::title, title_page, 1, width);
    if (!out.empty()) out.front().new_page = true;

    for (int c = 0; c < static_cast<int>(book.chapters.size()); ++c) {
        const std::size_t begin = out.size();
        const TextView heading = *text.find(c, -1);
        if (!heading.empty()) {
            centered(heading, LineKind::heading, c, -1, width);
            blank(c, -1, static_cast<int>(heading.size()));
        } else if (c > 0) {
            blank_before(c, -1);
        }
        const auto& blocks = book.chapters[static_cast<std::size_t>(c)].blocks;
        for (int b = 0; b < static_cast<int>(blocks.size()); ++b) {
            const TextView t = *text.find(c, b);
            const int length = static_cast<int>(t.size());
            const Kind kind = blocks[static_cast<std::size_t>(b)].kind;
            const Kind before = b ? blocks[static_cast<std::size_t>(b) - 1].kind : Kind::paragraph;
            switch (kind) {
                case Kind::paragraph: {
                    const auto lines = wrap_lines(t, width - indent, width);
                    for (std::size_t i = 0; i < lines.size(); ++i) {
                        const int x = i ? 0 : indent;
                        const int fill = justify && i + 1 < lines.size() ? width - x : 0;
                        out.push_back({t, lines[i].first, lines[i].second, LineKind::text, c, b, x, fill});
                    }
                    break;
                }
                case Kind::quote:
                    if (before != Kind::quote && before != Kind::author) blank(c, b);
                    for (const auto& [from, to] : wrap_lines(t, width - quote_indent - 2, width - quote_indent - 2)) {
                        out.push_back({t, from, to, LineKind::quote, c, b, std::min(quote_indent, width / 3)});
                    }
                    break;
                case Kind::author:
                    for (const auto& [from, to] : wrap_lines(t, width - quote_indent, width - quote_indent)) {
                        const int used = columns_of(t.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(to - from)));
                        out.push_back({t, from, to, LineKind::author, c, b, std::max(0, width - used)});
                    }
                    blank(c, b, length);
                    break;
                case Kind::verse: {
                    int lead = 0;
                    while (lead < length && t[static_cast<std::size_t>(lead)] == U' ') ++lead;
                    lead = std::min(lead, width / 3);
                    bool first = true;
                    for (const auto& [from, to] : wrap_lines(t, width - lead, width - lead - 2)) {
                        out.push_back({t, from, to, LineKind::text, c, b, lead + (first ? 0 : 2)});
                        first = false;
                    }
                    break;
                }
                case Kind::heading:
                    blank_before(c, b);
                    centered(t, LineKind::heading, c, b, width - 4);
                    blank(c, b, length);
                    break;
                case Kind::gap:
                    blank_before(c, b);
                    break;
                case Kind::separator:
                    blank_before(c, b);
                    out.push_back({stars, 0, static_cast<int>(stars.size()), LineKind::separator, c, b,
                                   std::max(0, (width - static_cast<int>(stars.size())) / 2)});
                    blank(c, b, 1);
                    break;
            }
        }
        // A chapter with a title starts a new page; parts without one just go on.
        if (begin < out.size() && (!heading.empty() || c == 0)) out[begin].new_page = true;
    }
    while (!out.empty() && out.back().kind == LineKind::blank) out.pop_back();
    return out;
}

std::vector<PageRange> paginate(const std::vector<PageLine>& lines, int height) {
    height = std::max(3, height);
    std::vector<PageRange> pages;
    const int n = static_cast<int>(lines.size());
    const auto kind = [&](int i) { return lines[static_cast<std::size_t>(i)].kind; };
    int start = -1;
    for (int i = 0; i < n;) {
        const int used = start < 0 ? 0 : i - start;
        const auto turn = [&](int next) {
            pages.push_back({start, i});
            start = next;
        };
        if (used && lines[static_cast<std::size_t>(i)].new_page) {
            turn(-1);
            continue;
        }
        if (start < 0) {
            if (kind(i) == LineKind::blank) {
                ++i;
                continue;
            }
            start = i;
        } else if (used >= height) {
            turn(-1);
            continue;
        } else if (kind(i) == LineKind::heading) {
            int end = i;
            while (end < n && kind(end) == LineKind::heading) ++end;
            // The heading, the empty line after it and two lines of text; a long heading is not moved twice.
            if (kind(i - 1) != LineKind::heading && used + end - i + 3 > height) turn(i);
        }
        ++i;
    }
    if (start >= 0) pages.push_back({start, n});
    for (PageRange& p : pages) {
        while (p.end > p.first && kind(p.end - 1) == LineKind::blank) --p.end;
    }
    if (pages.empty()) pages.push_back({0, 0});
    return pages;
}

}  // namespace dorli
