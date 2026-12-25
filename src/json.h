// JSON as Dornix Library writes it.
#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace dorli {

using Json = nlohmann::ordered_json;        // keeps the order of the keys

// Python writes the bytes of a file name that are not UTF-8 as lone surrogates, "\udcff", which no string of
// UTF-8 can hold. In memory they are characters for private use from this one on: U+DCFF is U+10DCFF.
inline constexpr char32_t surrogate_shift = 0x100000;

// Nothing if it is not JSON, or if it cannot be written back without a loss.
std::optional<Json> parse_json(std::string_view text);
std::string dump_json(const Json& value);

}  // namespace dorli
