#include "notes.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <tuple>
#include <unordered_map>

#include "library.h"
#include "times.h"

namespace dorli {

namespace {

constexpr int quote_size = 60;              // characters of the quote kept for a place to read from
constexpr int ends_size = 16;               // characters at each end of a changed quote, or beside it, that are still the same
constexpr std::size_t candidates = 50;      // the places nearest to the old one that are compared with a changed quote
constexpr double alike = 0.75;              // how much of a changed quote has to be the same
constexpr int context = 32;                 // characters kept before and after the quote

int length(TextView text) { return static_cast<int>(text.size()); }

TextView piece(TextView text, int start, int end) {
    const int size = length(text);
    start = std::clamp(start, 0, size);
    end = std::clamp(end, start, size);
    return text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
}

Text text_in(const Json& data, const char* key) {
    const auto found = data.find(key);
    return found != data.end() && found->is_string() ? from_utf8(found->get_ref<const std::string&>()) : Text();
}

std::string string_in(const Json& data, const char* key) {
    const auto found = data.find(key);
    return found != data.end() && found->is_string() ? found->get<std::string>() : "";
}

std::optional<int> number_in(const Json& data, const char* key) {
    const auto found = data.is_object() ? data.find(key) : data.end();
    if (!data.is_object() || found == data.end() || !found->is_number()) return std::nullopt;
    const double n = found->get<double>();
    if (!(n > -2e9 && n < 2e9)) return std::nullopt;
    return static_cast<int>(n);
}

std::vector<int> all_places(TextView text, TextView what) {
    std::vector<int> out;
    if (what.empty()) return out;
    for (std::size_t i = text.find(what); i != text.npos; i = text.find(what, i + what.size())) out.push_back(static_cast<int>(i));
    return out;
}

// How alike two texts are, from 0 to 1, as difflib.SequenceMatcher counts it: the longest common piece, then the same
// on both sides of it.
class Matcher {
public:
    Matcher(TextView a, TextView b) : a_(a), b_(b), lengths_(b.size() + 1), next_(b.size() + 1) {
        for (std::size_t j = 0; j < b.size(); ++j) where_[b[j]].push_back(j);
    }
    // No less than ratio(), and quick.
    double limit() const {
        std::unordered_map<char32_t, int> left;
        for (const char32_t c : b_) ++left[c];
        std::size_t same = 0;
        for (const char32_t c : a_) same += left[c]-- > 0;
        return part(same);
    }
    double ratio() { return part(common(0, a_.size(), 0, b_.size())); }

private:
    double part(std::size_t same) const {
        const std::size_t total = a_.size() + b_.size();
        return total ? 2.0 * static_cast<double>(same) / static_cast<double>(total) : 1.0;
    }
    std::size_t common(std::size_t a1, std::size_t a2, std::size_t b1, std::size_t b2) {
        std::size_t same = 0;
        std::vector<std::array<std::size_t, 4>> todo = {{a1, a2, b1, b2}};
        while (!todo.empty()) {
            const auto [alo, ahi, blo, bhi] = todo.back();
            todo.pop_back();
            std::size_t best_a = alo, best_b = blo, best = 0;
            std::fill(lengths_.begin(), lengths_.end(), 0);
            for (std::size_t i = alo; i < ahi; ++i) {
                std::fill(next_.begin(), next_.end(), 0);
                if (const auto found = where_.find(a_[i]); found != where_.end()) {
                    for (const std::size_t j : found->second) {
                        if (j < blo) continue;
                        if (j >= bhi) break;
                        const std::size_t k = next_[j + 1] = lengths_[j] + 1;
                        if (k > best) best_a = i + 1 - k, best_b = j + 1 - k, best = k;
                    }
                }
                std::swap(lengths_, next_);
            }
            if (!best) continue;
            same += best;
            if (alo < best_a && blo < best_b) todo.push_back({alo, best_a, blo, best_b});
            if (best_a + best < ahi && best_b + best < bhi) todo.push_back({best_a + best, ahi, best_b + best, bhi});
        }
        return same;
    }

    TextView a_, b_;
    std::unordered_map<char32_t, std::vector<std::size_t>> where_;
    std::vector<std::size_t> lengths_, next_;       // of the common piece that ends before each character of b
};

int same_before(TextView a, TextView b) {
    int n = 0;
    while (n < length(a) && n < length(b) && a[a.size() - 1 - static_cast<std::size_t>(n)] == b[b.size() - 1 - static_cast<std::size_t>(n)]) ++n;
    return n;
}

int same_after(TextView a, TextView b) {
    int n = 0;
    while (n < length(a) && n < length(b) && a[static_cast<std::size_t>(n)] == b[static_cast<std::size_t>(n)]) ++n;
    return n;
}

// The place of the quote that is most like the old one: by the text around it, then by the distance.
std::optional<Place> search(const BookText& book, const Json& anchor, const Place& old, TextView quote) {
    const Text prefix = text_in(anchor, "prefix"), suffix = text_in(anchor, "suffix");
    std::optional<Place> best;
    std::tuple<int, int, int, int> best_rank;
    for (const BookText::Part& p : book.parts()) {
        const TextView text = p.text;
        for (std::size_t at = text.find(quote); at != text.npos; at = text.find(quote, at + 1)) {
            const int i = static_cast<int>(at), end = i + length(quote);
            const int same = same_before(prefix, piece(text, i - length(prefix), i)) + same_after(suffix, piece(text, end, end + length(suffix)));
            const std::tuple rank(same, -std::abs(p.chapter - old.chapter), -std::abs(p.block - old.block), -std::abs(i - old.start));
            if (!best || rank > best_rank) best = Place{p.chapter, p.block, i}, best_rank = rank;
        }
    }
    return best;
}

std::string new_id() {
    static std::random_device device;
    char out[17];
    std::snprintf(out, sizeof out, "%08x%08x", static_cast<unsigned>(device()), static_cast<unsigned>(device()));
    return out;
}

Json new_note(const BookText& book, const Place& place) {
    double before = 0, total = 0;
    for (const BookText::Part& p : book.parts()) {
        const auto size = static_cast<double>(p.text.size());
        if (std::pair(p.chapter, p.block) < std::pair(place.chapter, place.block)) before += size;
        total += size;
    }
    const std::string now = utc_now();
    return {{"id", new_id()},
            {"created", now},
            {"changed", now},
            {"chapter", book.title_at(place.chapter)},
            {"percent", one_digit((before + place.start) * 100.0 / std::max(1.0, total))}};
}

}  // namespace

// ---------------------------------------------------------------- the text
BookText::BookText(const Book& book) {
    for (std::size_t c = 0; c < book.chapters.size(); ++c) {
        const Chapter& chapter = book.chapters[c];
        chapters_.push_back(parts_.size());
        titled_.push_back(!chapter.title.empty());
        if (!chapter.title.empty()) parts_.push_back({static_cast<int>(c), -1, from_utf8(chapter.title)});
        for (std::size_t b = 0; b < chapter.blocks.size(); ++b) {
            parts_.push_back({static_cast<int>(c), static_cast<int>(b), from_utf8(chapter.blocks[b].text)});
        }
    }
    chapters_.push_back(parts_.size());
}

const Text* BookText::find(int chapter, int block) const {
    if (chapter < 0 || chapter + 1 >= static_cast<int>(chapters_.size())) return nullptr;
    const auto c = static_cast<std::size_t>(chapter);
    if (block == -1) return titled_[c] ? &parts_[chapters_[c]].text : &empty_;
    const std::size_t at = chapters_[c] + titled_[c] + static_cast<std::size_t>(block);
    return block >= 0 && at < chapters_[c + 1] ? &parts_[at].text : nullptr;
}

std::size_t BookText::index(int chapter, int block) const {
    const auto at = std::lower_bound(parts_.begin(), parts_.end(), std::pair(chapter, block),
                                     [](const Part& p, const std::pair<int, int>& x) { return std::pair(p.chapter, p.block) < x; });
    return static_cast<std::size_t>(at - parts_.begin());
}

std::string BookText::title_at(int chapter) const {
    for (int c = std::min(chapter, static_cast<int>(titled_.size()) - 1); c >= 0; --c) {
        if (titled_[static_cast<std::size_t>(c)]) return to_utf8(*find(c, -1));
    }
    return "";
}

// ---------------------------------------------------------------- anchors
Json make_anchor(const BookText& book, Place place, int end) {
    Json out = {{"chapter", place.chapter}, {"block", place.block}, {"start", place.start}, {"parser", parser_version}};
    const Text* text = book.find(place.chapter, place.block);
    if (!text) return out;
    if (end < 0) end = std::min(length(*text), place.start + quote_size);
    out["end"] = end;
    out["exact"] = to_utf8(piece(*text, place.start, end));
    out["prefix"] = to_utf8(piece(*text, place.start - context, place.start));
    out["suffix"] = to_utf8(piece(*text, end, end + context));
    return out;
}

std::optional<Place> find_place(const BookText& book, const Json& anchor) {
    const auto chapter = number_in(anchor, "chapter"), block = number_in(anchor, "block"), start = number_in(anchor, "start");
    if (!chapter || !block || !start) return std::nullopt;
    const Place place{*chapter, *block, *start};
    if (place.chapter == -1) return place;
    const Text quote = text_in(anchor, "exact");
    const Text* text = book.find(place.chapter, place.block);
    if (text && place.start >= 0 && place.start <= length(*text) &&
        piece(*text, place.start, place.start + length(quote)) == quote &&
        (!quote.empty() || number_in(anchor, "parser") == parser_version)) {
        return place;
    }
    if (quote.empty()) return std::nullopt;
    return search(book, anchor, place, quote);
}

std::optional<Range> find_range(const BookText& book, const Json& anchor) {
    const Text quote = text_in(anchor, "exact");
    const int size = length(quote);
    if (const auto p = find_place(book, anchor)) return Range{p->chapter, p->block, p->start, p->start + size};
    if (size < ends_size) return std::nullopt;
    const auto chapter = number_in(anchor, "chapter"), block = number_in(anchor, "block");
    if (!chapter || !block) return std::nullopt;
    const Text before = text_in(anchor, "prefix"), after = text_in(anchor, "suffix");
    const TextView prefix = piece(before, length(before) - ends_size, length(before)), suffix = piece(after, 0, ends_size);
    struct Found {
        int chapters, blocks;           // how far it is from the old place
        Range range;
        auto operator<=>(const Found&) const = default;
    };
    std::vector<Found> found;
    for (const BookText::Part& p : book.parts()) {
        const TextView text = p.text;
        // It began with these letters, or right after those; the same with the end.
        std::vector<int> starts = all_places(text, piece(quote, 0, ends_size));
        if (length(prefix) == ends_size) {
            for (const int i : all_places(text, prefix)) starts.push_back(i + ends_size);
        } else if (text.starts_with(prefix)) {
            starts.push_back(length(prefix));       // the first words of a paragraph
        }
        if (starts.empty()) continue;
        std::vector<int> ends;
        for (const int i : all_places(text, piece(quote, size - ends_size, size))) ends.push_back(i + ends_size);
        if (length(suffix) == ends_size) {
            for (const int i : all_places(text, suffix)) ends.push_back(i);
        } else if (text.ends_with(suffix)) {
            ends.push_back(length(text) - length(suffix));
        }
        if (ends.empty()) continue;
        for (const int start : starts) {
            const int end = *std::min_element(ends.begin(), ends.end(), [&](int a, int b) {
                return std::abs(a - start - size) < std::abs(b - start - size);
            });
            if (std::abs(end - start - size) <= size / 4 && end > start) {
                found.push_back({std::abs(p.chapter - *chapter), std::abs(p.block - *block), {p.chapter, p.block, start, end}});
            }
        }
    }
    std::sort(found.begin(), found.end());
    if (found.size() > candidates) found.resize(candidates);
    std::optional<Range> best;
    double rank = alike;
    for (const Found& f : found) {
        const Text& text = *book.find(f.range.chapter, f.range.block);
        Matcher matcher(piece(quote, 0, 1000), piece(text, f.range.start, std::min(f.range.end, f.range.start + 1000)));
        if (matcher.limit() <= rank) continue;
        if (const double r = matcher.ratio(); r > rank) best = f.range, rank = r;
    }
    return best;
}

// ---------------------------------------------------------------- words
int without_reference(TextView text, int start, int end) {
    for (int i = start; i < end; ++i) {
        if (text[static_cast<std::size_t>(i)] != U'[') continue;
        int j = i + 1;
        while (j < end && j - i <= 4 && is_word_char(text[static_cast<std::size_t>(j)])) ++j;
        if (j == i + 1 || j >= end || text[static_cast<std::size_t>(j)] != U']') continue;
        const TextView rest = piece(text, j + 1, end);
        if (std::any_of(rest.begin(), rest.end(), is_word_char)) continue;
        return i > start ? i : end;
    }
    return end;
}

std::pair<int, int> core_of(TextView text, int start, int end) {
    end = without_reference(text, start, end);
    int a = start, b = end;
    while (a < end && !is_word_char(text[static_cast<std::size_t>(a)])) ++a;
    if (a == end) return {start, end};
    while (!is_word_char(text[static_cast<std::size_t>(b - 1)])) --b;
    return {a, b};
}

std::vector<std::pair<int, int>> words_of(TextView text) {
    constexpr char32_t dash = 0x2014;           // without spaces it divides words too
    std::vector<std::pair<int, int>> all, good;
    const int size = length(text);
    const auto at = [&](int i) { return text[static_cast<std::size_t>(i)]; };
    for (int i = 0; i < size;) {
        if (is_space(at(i))) {
            ++i;
            continue;
        }
        const int start = i;
        bool letters = false;
        while (i < size && !is_space(at(i)) && at(i) != dash) letters = is_word_char(at(i++)) || letters;
        while (i < size && at(i) == dash) ++i;
        all.emplace_back(start, i);
        if (letters) good.emplace_back(start, i);
    }
    return good.empty() ? all : good;
}

// ---------------------------------------------------------------- notes
double one_digit(double n) {
    char out[32];
    std::snprintf(out, sizeof out, "%.1f", n);
    return Json::parse(out).get<double>();          // whatever the locale is
}

int color_index(const std::string& color) {
    const auto found = std::find(note_colors.begin(), note_colors.end(), color);
    return found == note_colors.end() ? -1 : static_cast<int>(found - note_colors.begin());
}

Json new_bookmark(const BookText& book, Place place, const std::string& name) {
    Json out = new_note(book, place);
    out["name"] = name;
    out["place"] = make_anchor(book, place);
    return out;
}

Json new_highlight(const BookText& book, Place start, Place end, const std::string& color, const std::string& comment) {
    Json out = new_note(book, start), parts = Json::array();
    for (std::size_t i = book.index(start.chapter, start.block); i < book.parts().size(); ++i) {
        const BookText::Part& p = book.parts()[i];
        const std::pair here(p.chapter, p.block);
        if (here > std::pair(end.chapter, end.block)) break;
        const int a = here == std::pair(start.chapter, start.block) ? start.start : 0;
        const int b = here == std::pair(end.chapter, end.block) ? end.start : length(p.text);
        if (a < b) parts.push_back(make_anchor(book, {p.chapter, p.block, a}, b));
    }
    out["color"] = color;
    out["comment"] = comment;
    out["parts"] = std::move(parts);
    return out;
}

bool is_bookmark(const Json& note) { return note.contains("place"); }

bool is_note(const Json& note) {
    const auto anchor = [](const Json& a) { return number_in(a, "chapter") && number_in(a, "block") && number_in(a, "start"); };
    if (!note.is_object() || string_in(note, "id").empty()) return false;
    if (is_bookmark(note)) return anchor(note["place"]);
    const auto parts = note.find("parts");
    return parts != note.end() && parts->is_array() && !parts->empty() && std::all_of(parts->begin(), parts->end(), anchor);
}

std::vector<Range> places_of(const BookText& book, const Json& note) {
    std::vector<Range> out;
    if (is_bookmark(note)) {
        if (const auto r = find_range(book, note["place"])) out.push_back({r->chapter, r->block, r->start, r->start});
        return out;
    }
    for (const Json& part : note["parts"]) {
        if (const auto r = find_range(book, part)) out.push_back(*r);
    }
    return out;
}

std::string quote_of(const Json& note) {
    if (is_bookmark(note)) return string_in(note["place"], "exact");
    std::string out;
    for (const Json& part : note["parts"]) out += (out.empty() ? "" : "\n") + string_in(part, "exact");
    return out;
}

std::string caption_of(const Json& note) {
    const std::string comment = string_in(note, "comment");
    return comment.empty() ? string_in(note, "name") : comment;
}

std::vector<Json> notes_of(const Json& card) {
    std::vector<Json> out;
    for (const char* kind : {"bookmarks", "highlights"}) {
        const auto found = card.find(kind);
        if (found != card.end()) out.insert(out.end(), found->begin(), found->end());
    }
    return out;
}

Place first_place(const Json& note) {
    const Json& a = is_bookmark(note) ? note["place"] : note["parts"][0];
    return {number_in(a, "chapter").value_or(0), number_in(a, "block").value_or(0), number_in(a, "start").value_or(0)};
}

void put_note(Json& card, const Json& note) {
    Json& all = card[is_bookmark(note) ? "bookmarks" : "highlights"];
    if (!all.is_array()) all = Json::array();
    for (Json& n : all) {
        if (n["id"] == note["id"]) {
            n = note;
            return;
        }
    }
    all.push_back(note);
}

bool drop_note(Json& card, const std::string& id) {
    bool dropped = false;
    for (const char* kind : {"bookmarks", "highlights"}) {
        const auto found = card.find(kind);
        if (found == card.end() || !found->is_array()) continue;
        Json& all = *found;
        for (std::size_t i = all.size(); i-- > 0;) {
            if (all[i]["id"] != id) continue;
            all.erase(i);
            dropped = true;
        }
    }
    return dropped;
}

const Json* find_note(const Json& card, const std::string& id) {
    for (const char* kind : {"bookmarks", "highlights"}) {
        const auto all = card.find(kind);
        if (all == card.end()) continue;
        for (const Json& n : *all) {
            if (n["id"] == id) return &n;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- Markdown
namespace {

// The text as it is, whatever signs it has.
std::string escaped(TextView text) {
    std::string out;
    for (const Text& line : split_lines(text)) {
        if (!out.empty()) out += "\n";
        const std::size_t first = line.size() - lstrip(line).size();
        std::size_t digits = first;
        while (digits < line.size() && line[digits] >= U'0' && line[digits] <= U'9') ++digits;
        const auto ends = [&](std::size_t i) { return i >= line.size() || is_space(line[i]); };
        std::size_t mark = line.npos;               // a sign that would make a heading or a list
        if (first < line.size() && (line[first] == U'#' || line[first] == U'+' || line[first] == U'-')) {
            std::size_t i = first;
            while (line[first] == U'#' && i + 1 < line.size() && line[i + 1] == U'#') ++i;
            if (ends(i + 1)) mark = first;
        } else if (digits > first && digits < line.size() && (line[digits] == U'.' || line[digits] == U')') && ends(digits + 1)) {
            mark = digits;
        }
        Text safe;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (i == mark || TextView(U"\\`*_[]<>").find(line[i]) != TextView::npos) safe += U'\\';
            safe += line[i];
        }
        out += to_utf8(safe);
    }
    return out;
}

std::string escaped(const std::string& text) { return escaped(strip(from_utf8(text))); }

}  // namespace

std::string notes_as_markdown(const Json& card, const std::vector<Json>& notes, const NoteLabels& labels) {
    std::string out = "# " + escaped(card_text(card, "title")) + "\n\n";
    const auto add = [&](const std::string& text) {
        if (!text.empty()) out += text + "\n\n";
    };
    std::string authors, about;
    for (const std::string& a : card_list(card, "authors")) authors += (authors.empty() ? "" : ", ") + a;
    for (const char* field : {"publisher", "year"}) {
        const std::string value = card_text(card, field);
        if (!value.empty()) about += (about.empty() ? "" : ", ") + value;
    }
    add(escaped(authors));
    add(escaped(about));
    if (const std::string mine = escaped(card_text(card, "note")); !mine.empty()) {
        add("## " + labels.about);
        add(mine);
    }
    std::optional<std::string> chapter;
    for (const Json& n : notes) {
        if (const std::string c = string_in(n, "chapter"); c != chapter) {
            chapter = c;
            add("## " + (c.empty() ? "* * *" : escaped(c)));
        }
        std::string kind;
        if (is_bookmark(n)) {
            const std::string name = escaped(string_in(n, "name")), text = escaped(quote_of(n));
            add("**" + labels.bookmark + "**" + (name.empty() ? "" : ": " + name));
            if (!text.empty()) add("> " + text + "\u2026");
        } else {
            std::string quote;
            for (const Json& part : n["parts"]) quote += (quote.empty() ? "> " : "\n>\n> ") + escaped(string_in(part, "exact"));
            add(quote);
            add(escaped(string_in(n, "comment")));
            const std::string color = string_in(n, "color");
            kind = color.empty() ? labels.comment : labels.color(color);
        }
        std::string line = kind;
        for (const std::string& s : {string_in(n, "created").substr(0, 10), std::to_string(number_in(n, "percent").value_or(0)) + "%"}) {
            if (!s.empty()) line += (line.empty() ? "" : ", ") + s;
        }
        add("*" + line + "*");
    }
    out.pop_back();
    return out;
}

}  // namespace dorli
