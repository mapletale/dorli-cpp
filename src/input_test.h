#pragma once

#include <string>

namespace dorli {

// dorli-cpp --input-test FILE: a window to try the keyboard of a terminal. F2 saves the text into the file.
int input_test(const std::string& path);

}  // namespace dorli
