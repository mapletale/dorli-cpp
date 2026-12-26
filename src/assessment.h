// The opinion of an AI about a book, in the form of Dornix Library. It comes from outside, so every value is checked.
#pragma once

#include <optional>

#include "json.h"

namespace dorli {

// 8, 8.0, "8/10", "12+" and "12-15 years" -> the first number, or nothing if it is out of the range.
std::optional<int> opinion(const Json& data, const char* key, int low, int high);

// The known keys with checked values and nothing empty; an empty object if there is no assessment in it.
Json checked_assessment(const Json& data);

}  // namespace dorli
