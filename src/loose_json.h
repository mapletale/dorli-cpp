// JSON with the mistakes that AI chats and copying make: curly quotes, quotes that are not escaped, commas too many or
// too few, comments, None and True, an end that is cut off.
#pragma once

#include <optional>

#include "json.h"
#include "text.h"

namespace dorli {

struct LooseJson {
    Json value;
    std::size_t end = 0;        // where the text goes on
    bool cut = false;           // the text has ended before the value
};
// The value that begins at this place. Nothing if there is none, even with the mistakes above.
std::optional<LooseJson> loose_json(TextView text, std::size_t from);
// The same for JSON without mistakes; only ends of lines may stand inside strings. steps: how much work may be done
// yet, for texts with a great many brackets.
std::optional<LooseJson> strict_json(TextView text, std::size_t from, std::size_t& steps);

}  // namespace dorli
