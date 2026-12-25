// What the program does without its windows, for scripts and for a look at a library.
#pragma once

#include <string>
#include <vector>

namespace dorli {

// They return the exit code of the program: 0, or 1 if there was something to complain about.
int scan_command(const std::vector<std::string>& folders);
int add_command(const std::vector<std::string>& files);
int find_command(const std::string& query);

}  // namespace dorli
