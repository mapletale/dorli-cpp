// Regular expressions of PCRE2 over the text of a book.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "text.h"

namespace dorli {

// What Python means by \w, \s and \d, for use inside [...]. The short forms mean other sets here, and the sets
// depend on the version of PCRE2.
#define DORLI_RE_W R"(\p{L}\p{N}_)"
#define DORLI_RE_S R"(\x09-\x0d\x1c-\x20\x85\xa0\x{1680}\x{2000}-\x{200a}\x{2028}\x{2029}\x{202f}\x{205f}\x{3000})"
#define DORLI_RE_D R"(\p{Nd})"

struct Match {
    TextView text;                              // the whole text that was searched
    std::vector<std::size_t> bounds;            // start and end of every group; npos if it took no part

    std::size_t start(std::size_t group = 0) const { return bounds[2 * group]; }
    std::size_t end(std::size_t group = 0) const { return bounds[2 * group + 1]; }
    bool has(std::size_t group) const { return bounds[2 * group] != TextView::npos; }
    TextView operator[](std::size_t group) const {
        return has(group) ? text.substr(start(group), end(group) - start(group)) : TextView();
    }
};

class Regex {
public:
    // options: i ignores the case, s lets a dot be a line end, m lets ^ and $ be at every line. "\n" ends lines.
    explicit Regex(std::string_view pattern, std::string_view options = "");

    // The first match at from or later. A match that takes too many steps counts as none.
    std::optional<Match> search(TextView text, std::size_t from = 0) const { return find(text, from, false); }
    // Only a match that begins at the start of the text.
    std::optional<Match> match(TextView text) const { return find(text, 0, true); }
    // A match looks into the text, so the text has to stay.
    std::optional<Match> search(Text&& text, std::size_t from = 0) const = delete;
    std::optional<Match> match(Text&& text) const = delete;
    bool test(TextView text) const { return search(text).has_value(); }

    Text replace(TextView text, const std::function<Text(const Match&)>& with) const;
    Text replace(TextView text, TextView with) const;
    std::vector<Text> split(TextView text) const;

private:
    std::optional<Match> find(TextView text, std::size_t from, bool at_start) const;

    std::shared_ptr<void> code_;
};

}  // namespace dorli
