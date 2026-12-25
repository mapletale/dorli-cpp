// Pieces of the card and of the panel with the book: wrapped texts, values that work as filters, bars.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "json.h"
#include "themes.h"

namespace dorli {

// ---------------------------------------------------------- texts in columns
// At most so many columns of the text.
std::string clipped(std::string_view text, int width);
// The same, with "~" at the end if something is left out.
std::string shortened(std::string_view text, int width);
// The end of the text, with "..." before it if something is left out.
std::string clipped_left(std::string_view text, int width);
// Lines not wider than this, broken between words; a word that is too long is broken anywhere.
std::vector<std::string> wrapped(std::string_view text, int width);
std::string repeated(std::string_view what, int times);

// ---------------------------------------------------------- lines
// A run with a query is a link: choosing it shows the books that match.
struct Run {
    int x = 0;
    std::string text;
    Role role = Role::text;
    std::string query;
};
using Line = std::vector<Run>;
using Lines = std::vector<Line>;

struct Value {
    std::string text, query;
};

void append(Lines& to, Lines more);
Lines paragraphs(std::string_view text, int width, Role role = Role::text);
// Values one after another; a value goes to the next line as a whole if it can.
Lines flow(const std::vector<Value>& values, int width);
// A path goes to the next line after a separator, so that the name of the file stays whole if it can.
Lines path_lines(std::string_view path, int width);
Lines shifted(Lines lines, int dx);
// The label on the left, the lines next to it.
Lines labelled(const std::string& label, Lines lines, int room, Role role = Role::dim);
std::string link_at(const Line& line, int x);

// ---------------------------------------------------------- values of a card
// The name of a status in the language of the interface.
std::string status_name(const std::string& status);
std::string stars(int count);
std::string bar(int done, int total, int width);
// The values of a field and the filter that each of them stands for.
std::vector<Value> links(const Json& card, const std::string& field);

}  // namespace dorli
