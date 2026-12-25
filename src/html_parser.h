// The parser of HTML pages. It follows html.parser of Python 3.13 step by step: the paragraphs of a book must
// come out the same as in Dornix Library, or its notes would point at other places.
#pragma once

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "text.h"

namespace dorli {

struct Attribute {
    Text name;
    Text value;
};

// The value of an attribute, or an empty text. If there are several with one name, the last one counts.
TextView attribute(const std::vector<Attribute>& attributes, TextView name);

class HtmlParser {
public:
    virtual ~HtmlParser() = default;
    void parse(TextView page);

protected:
    virtual void start_tag(const Text& tag, const std::vector<Attribute>& attributes) = 0;
    virtual void end_tag(const Text& tag) = 0;
    virtual void empty_tag(const Text& tag, const std::vector<Attribute>& attributes) = 0;    // <br/>
    virtual void characters(Text text) = 0;

private:
    static constexpr std::size_t none = TextView::npos;

    void go_ahead(bool end);
    std::size_t parse_start_tag(std::size_t i);
    std::size_t parse_end_tag(std::size_t i);
    std::size_t raw_end(std::size_t from) const;
    void give(std::size_t from, std::size_t to);

    TextView page_;
    std::size_t at_ = 0;
    std::optional<Text> raw_;           // inside <script> and the like: only this end tag means anything
    bool escapable_ = true;
};

}  // namespace dorli
