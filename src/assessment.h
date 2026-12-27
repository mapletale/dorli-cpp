// The opinion of an AI about a book, in the form of Dornix Library. It comes from outside, so every value is checked.
#pragma once

#include <optional>

#include "json.h"
#include "text.h"

namespace dorli {

// A value as one clean line: no control characters, which could spoil the terminal. Empty for "null", "n/a" and the like.
Text clean_line(const Json& v, std::size_t limit = 1500, int depth = 0);

// 8, 8.0, "8/10", "12+" and "12-15 years" -> the first number, or nothing if it is out of the range.
std::optional<int> opinion(const Json& data, const char* key, int low, int high);

// The known keys with checked values and nothing empty; an empty object if there is no assessment in it.
Json checked_assessment(const Json& data);

}  // namespace dorli
