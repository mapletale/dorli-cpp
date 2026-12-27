#pragma once

#include <string>
#include <string_view>

namespace dorli {

// SHA-512 in 128 lower case hexadecimal digits: the sums of the files of FreeDict.
std::string sha512(std::string_view data);

}  // namespace dorli
