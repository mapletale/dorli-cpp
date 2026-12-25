#include "parsing.h"

#include <algorithm>
#include <iterator>

namespace dorli::parsing {

Text unmark(TextView text) {
    Text out;
    out.reserve(text.size());
    for (const char32_t c : text) {
        if (!is_mark(c)) out += c;
    }
    return out;
}

Text only_marks(TextView text) {
    Text out;
    for (const char32_t c : text) {
        if (is_mark(c)) out += c;
    }
    return out;
}

Text Marks::link(const std::optional<Key>& key) {
    if (!key || links_.size() >= max_marks) return {};
    links_.push_back(*key);
    return Text(1, static_cast<char32_t>(link_mark + links_.size() - 1));
}

Text Marks::target(const Key& key) {
    if (targets_.size() >= max_marks) return {};
    targets_.push_back(key);
    return Text(1, static_cast<char32_t>(target_mark + targets_.size() - 1));
}

Marks::Clean Marks::take_out(TextView text) const {
    Clean out;
    out.text.reserve(text.size());
    const bool used = !links_.empty() || !targets_.empty();
    std::vector<bool> closed;
    for (const char32_t c : text) {
        const bool known = used && is_mark(c) &&
                           (c >= target_mark ? c - target_mark < targets_.size()
                                             : c == end_mark || c - link_mark < links_.size());
        if (!known) {           // a character of the book itself
            out.text += c;
        } else if (c >= target_mark) {
            out.targets.emplace_back(out.text.size(), &targets_[c - target_mark]);
        } else if (c != end_mark) {
            out.links.push_back({out.text.size(), 0, &links_[c - link_mark]});
            closed.push_back(false);
        } else if (!closed.empty() && !closed.back()) {
            out.links.back().end = out.text.size();
            closed.back() = true;
        }
    }
    for (std::size_t i = 0; i < closed.size(); ++i) {
        if (!closed[i]) out.links[i].end = out.text.size();
    }
    return out;
}

namespace {

bool is_invisible(char32_t c) {
    return c == 0xAD || (c >= 0x200B && c <= 0x200D) || c == 0x2060 || c == 0xFEFF;
}

Text without_invisible(TextView text) {
    Text out;
    out.reserve(text.size());
    for (const char32_t c : text) {
        if (!is_invisible(c)) out += c;
    }
    return out;
}

}  // namespace

Text clean(TextView text) {
    Text out;
    out.reserve(text.size());
    bool space = false;
    for (const char32_t c : text) {
        if (is_invisible(c)) continue;
        if (c == U' ' || (c >= 9 && c <= 13) || c == 0x2028 || c == 0x2029) {
            space = true;
            continue;
        }
        if (space) out += U' ';
        space = false;
        out += c;
    }
    return Text(strip(out));
}

bool is_separator(TextView text) {
    const Text plain_text = unmark(text);
    const TextView t = strip(plain_text);
    if (t.empty() || t.size() > 40 || t.find_first_not_of(U'.') == t.npos) return false;
    static constexpr TextView signs = U"*-=_~#.\u2022\u00b7\u2013\u2014\u2042\u2234\u2235\u25cf\u25cb\u2731";
    if (t.size() >= 3) return std::all_of(t.begin(), t.end(), [](char32_t c) { return is_space(c) || signs.find(c) != signs.npos; });
    return t == U"**";
}

Text bracket(TextView text) {
    Text before, after;
    for (const char32_t c : only_marks(text)) (c == end_mark ? after : before) += c;
    const Text plain_text = unmark(text);
    before += U'[';
    before += strip(strip(plain_text), U"[]{}()*");
    before += U']';
    return before + after;
}

void add(std::vector<RawBlock>& blocks, Kind kind, TextView text) {
    if (kind == Kind::gap || kind == Kind::separator) {
        if (blocks.empty()) return;
        Kind& last = blocks.back().kind;
        if (last != Kind::gap && last != Kind::separator) {
            blocks.push_back({kind, {}});
        } else if (kind == Kind::separator) {
            last = kind;
        }
        return;
    }
    Text ready;
    if (kind == Kind::verse) {
        ready = without_invisible(text);
        ready.erase(rstrip(ready).size());
        ready = replace_all(ready, U"\t", U"    ");
        if (is_blank(ready)) return add(blocks, Kind::gap, {});
    } else {
        ready = clean(text);
    }
    if (ready.empty()) return;
    if ((kind == Kind::paragraph || kind == Kind::quote) && is_separator(ready)) return add(blocks, Kind::separator, {});
    blocks.push_back({kind, std::move(ready)});
}

namespace {

// Is it the same title, whatever its case and punctuation?
bool same_title(TextView a, TextView b) {
    const auto letters = [](TextView s) {
        Text out;
        for (const char32_t c : casefold(unmark(s))) {
            if (is_word_char(c)) out += c;
        }
        return out;
    };
    return letters(a) == letters(b);
}

bool has_text(const std::optional<Text>& title) { return title && !title->empty(); }

}  // namespace

std::vector<RawChapter> to_chapters(const std::vector<Item>& items, int split_level, std::optional<Text> first_title,
                                    const Breaks* breaks) {
    std::vector<RawChapter> out;
    out.push_back({std::move(first_title), {}});
    Text carry;             // the marks of an item that is not shown go to the next one
    for (const Item& it : items) {
        const Text* hit = nullptr;
        for (const Text& id : it.ids) {
            if (hit || !breaks) break;
            const auto found = breaks->find(id);
            if (found != breaks->end()) hit = &found->second;
        }
        if (hit) {
            const RawChapter& last = out.back();
            if (!last.blocks.empty() || (last.title && *last.title != *hit)) out.emplace_back();
            out.back().title = *hit;
        }
        if (it.type == Item::Type::ids || it.kind == Kind::separator || it.kind == Kind::gap || is_blank(it.text)) {
            carry += only_marks(it.text);
            if (it.type != Item::Type::ids) add(out.back().blocks, it.kind, {});
            continue;
        }
        Text text = it.text;
        text.insert(text.size() - lstrip(text).size(), carry);
        carry.clear();
        RawChapter& cur = out.back();
        if (it.kind != Kind::heading) {
            add(cur.blocks, it.kind, text);
            continue;
        }
        if (cur.blocks.empty() && has_text(cur.title) && same_title(text, *cur.title)) {
            cur.title->insert(0, only_marks(text));
            continue;
        }
        const bool started = !cur.blocks.empty() || has_text(cur.title);
        if (it.level && it.level <= split_level && !hit && (!cur.blocks.empty() || !has_text(cur.title))) {
            if (started) {
                out.push_back({std::move(text), {}});
            } else {
                cur.title = std::move(text);
            }
            continue;
        }
        if (!started && !breaks) {
            cur.title = std::move(text);
            continue;
        }
        add(cur.blocks, Kind::heading, text);
    }
    return out;
}

Levels heading_levels(const std::vector<Item>& items) {
    std::map<int, int> count;
    for (const Item& it : items) {
        if (it.type == Item::Type::block && it.kind == Kind::heading) ++count[it.level];
    }
    if (count.empty()) return {};
    const auto first = count.begin();
    if (count.size() > 1 && first->second == 1) return {std::next(first)->first, first->first};
    return {first->first, 0};
}

Text decimal(std::size_t n) { return ascii(std::to_string(n)); }

Text Notes::ref(const Text& key, const Text& label) {
    const auto [it, added] = numbers_.try_emplace(key, order_.size() + 1);
    if (added) order_.push_back(key);
    Text out = marks_.link(Key{false, U"note", key});
    out += U'[';
    out += label.empty() ? decimal(it->second) : label;
    out += U']';
    return out += end_mark;
}

void Notes::add_chapter(RawBook& book, bool keys_are_labels) {
    RawChapter ch{U"Notes", {}};
    for (std::size_t n = 0; n < order_.size(); ++n) {
        const Text& key = order_[n];
        Text lead = marks_.target(Key{false, U"note", key}) + (keys_are_labels ? key : decimal(n + 1)) + U". ";
        bool any = false;
        for (const Text& paragraph : text[key]) {
            if (is_blank(paragraph)) continue;
            add(ch.blocks, Kind::paragraph, lead + paragraph);
            lead.clear();
            any = true;
        }
        if (!any) add(ch.blocks, Kind::paragraph, lead);
    }
    if (!ch.blocks.empty()) book.chapters.push_back(std::move(ch));
}

bool is_address(TextView href) {
    return starts_ascii(href, "http:") || starts_ascii(href, "https:") || starts_ascii(href, "mailto:") ||
           starts_ascii(href, "ftp:");
}

}  // namespace dorli::parsing
