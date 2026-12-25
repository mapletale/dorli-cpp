#pragma once

#include <string>
#include <string_view>

namespace dorli {

// SHA-256 in 64 lower case hexadecimal digits. A book is recognized by it, never by its path.
std::string sha256(std::string_view data);

}  // namespace dorli
