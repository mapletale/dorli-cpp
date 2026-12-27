#include "layout.h"

#include <algorithm>
#include <cstdlib>

#include "ai.h"
#include "library.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::string_view separator = " · ";

// The old console of Windows and the console of Linux have no stars in their fonts.
bool has_stars() {
    static const bool yes = [] {
#ifdef _WIN32
        return !environment("WT_SESSION").empty();
#else
        return environment("TERM") != Path("linux");
#endif
    }();
    return yes;
}

}  // namespace

std::string clipped(std::string_view text, int width) {
    int used = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t next = next_char(text, i);
        used += char_width(text.substr(i, next - i));
        if (used > width) break;
        i = next;
    }
    return std::string(text.substr(0, i));
}

std::string shortened(std::string_view text, int width) {
    if (text_width(text) <= width) return std::string(text);
    return width < 1 ? "" : clipped(text, width - 1) + "~";
}

std::string clipped_left(std::string_view text, int width) {
    if (text_width(text) <= width) return std::string(text);
    int used = 3;
    std::size_t i = text.size();
    while (i > 0) {
        const std::size_t before = prev_char(text, i);
        used += char_width(text.substr(before, i - before));
        if (used > width) break;
        i = before;
    }
    return clipped("..." + std::string(text.substr(i)), std::max(0, width));
}

std::vector<std::string> wrapped(std::string_view text, int width) {
    width = std::max(width, 2);
    std::vector<std::string> out;
    std::string line;
    int used = 0;
    const auto finish = [&] {
        out.push_back(std::move(line));
        line.clear();
        used = 0;
    };
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '\n') {
            finish();
            ++i;
            continue;
        }
        // Spaces and the word after them.
        const std::size_t word = std::min(text.find_first_not_of(' ', i), text.size());
        const std::size_t end = std::min(text.find_first_of(" \n", word), text.size());
        const int gap = static_cast<int>(word - i), size = text_width(text.substr(word, end - word));
        if (word == end) {              // spaces at the end of the line
            i = end;
            continue;
        }
        if (used > 0 && used + gap + size > width) {
            finish();
        } else {
            const int pad = std::min(gap, width - 1);
            line.append(static_cast<std::size_t>(pad), ' ');
            used += pad;
        }
        for (i = word; i < end;) {
            const std::size_t next = next_char(text, i);
            const int w = char_width(text.substr(i, next - i));
            if (used > 0 && used + w > width) finish();
            line += text.substr(i, next - i);
            used += w;
            i = next;
        }
    }
    finish();
    return out;
}

std::string repeated(std::string_view what, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += what;
    return out;
}

// ---------------------------------------------------------------- lines
void append(Lines& to, Lines more) {
    to.insert(to.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
}

Lines paragraphs(std::string_view text, int width, Role role) {
    Lines out;
    for (std::string& line : wrapped(text, width)) out.push_back({{0, std::move(line), role, ""}});
    return out;
}

Lines flow(const std::vector<Value>& values, int width) {
    Lines out(1);
    int x = 0;
    for (const Value& v : values) {
        const Role role = v.query.empty() ? Role::text : Role::link;
        const int size = text_width(v.text), between = text_width(separator);
        if (x > 0 && x + between + size > width) {
            out.emplace_back();
            x = 0;
        }
        if (x > 0) {
            out.back().push_back({x, std::string(separator), Role::dim, ""});
            x += between;
        }
        if (x + size <= width) {
            out.back().push_back({x, v.text, role, v.query});
            x += size;
            continue;
        }
        for (const std::string& part : wrapped(v.text, width)) {
            if (!out.back().empty()) out.emplace_back();
            out.back().push_back({0, part, role, v.query});
            x = text_width(part);
        }
    }
    return out;
}

Lines path_lines(std::string_view path, int width) {
    std::vector<std::string> rows(1);
    for (std::size_t i = 0; i < path.size();) {
        const std::size_t slash = path.find_first_of("/\\", i);
        const std::size_t end = slash == path.npos ? path.size() : slash + 1;
        const std::string part(path.substr(i, end - i));
        if (!rows.back().empty() && text_width(rows.back() + part) > width) rows.emplace_back();
        rows.back() += part;
        i = end;
    }
    Lines out;
    for (const std::string& r : rows) append(out, paragraphs(r, width, Role::dim));
    return out;
}

Lines shifted(Lines lines, int dx) {
    for (Line& line : lines) {
        for (Run& r : line) r.x += dx;
    }
    return lines;
}

Lines labelled(const std::string& label, Lines lines, int room, Role role) {
    lines = shifted(std::move(lines), room);
    if (lines.empty()) lines.emplace_back();
    lines.front().insert(lines.front().begin(), Run{0, label, role, ""});
    return lines;
}

std::string link_at(const Line& line, int x) {
    for (const Run& r : line) {
        if (!r.query.empty() && r.x <= x && x < r.x + text_width(r.text)) return r.query;
    }
    return "";
}

// ---------------------------------------------------------------- values
std::string status_name(const std::string& status) {
    if (status == "new") return tr("Not started");
    if (status == "reading") return tr("Reading");
    if (status == "finished") return tr("Finished");
    if (status == "paused") return tr("On hold");
    return status;
}

std::string stars(int count) {
    if (count <= 0) return "";
    count = std::min(count, 5);
    return repeated(has_stars() ? "★" : "*", count) + repeated(has_stars() ? "☆" : ".", 5 - count);
}

std::string bar(int done, int total, int width) {
    const int full = total <= 0 ? 0 : std::clamp((done * width + total / 2) / total, 0, width);
    return repeated("█", full) + repeated("░", width - full);
}

std::vector<Value> links(const Json& card, const std::string& field) {
    if (field == "format") {
        const std::string kind = card["files"][0]["type"];
        if (kind.empty()) return {};
        return {{to_utf8(upper(from_utf8(kind))), exact_query("format", kind)}};
    }
    if (field == "ai") return opinion_links(assessment_of(card));
    if (field == "authors" || field == "genres" || field == "tags") {
        std::vector<Value> out;
        const std::string name = field.substr(0, field.size() - 1);
        for (const std::string& v : card_list(card, field)) out.push_back({printable(v), exact_query(name, v)});
        return out;
    }
    if (field == "rating") {
        const int n = card["rating"];
        if (n == 0) return {};
        return {{stars(n), "rating:" + std::to_string(n)}};
    }
    const std::string v = card_text(card, field);
    if (v.empty()) return {};
    if (field == "series" || field == "lang" || field == "publisher") return {{printable(v), exact_query(field, v)}};
    if (field == "status") return {{status_name(v), "status:" + v}};
    if (field == "year") {
        const std::size_t from = v.find_first_of("0123456789");
        const std::size_t to = from == v.npos ? from : v.find_first_not_of("0123456789", from);
        return {{printable(v), from == v.npos ? "" : "year:" + v.substr(from, to == v.npos ? to : to - from)}};
    }
    return {{printable(v), ""}};
}

}  // namespace dorli
