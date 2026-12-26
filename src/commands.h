// What the program does by its command line.
#pragma once

#include <string>
#include <vector>

namespace dorli {

// The windows of the program. paths: folders to scan and files to add.
int open_windows(const std::vector<std::string>& paths);

// The rest works without windows, for scripts and for a look at a library.
// They return the exit code of the program: 0, or 1 if there was something to complain about.
int scan_command(const std::vector<std::string>& folders);
int add_command(const std::vector<std::string>& files);
int backup_command(const std::string& file, bool with_books);
int import_command(const std::string& path);
int restore_command(const std::string& path);
int find_command(const std::string& query);

}  // namespace dorli
