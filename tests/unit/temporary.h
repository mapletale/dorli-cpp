#pragma once

#include <filesystem>
#include <random>
#include <string>

// A folder that disappears after the test. Its name has Cyrillic letters and a space on purpose.
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        path = std::filesystem::temp_directory_path() /
               std::filesystem::path(u8"dorli тест " + number());
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code e;
        std::filesystem::remove_all(path, e);
    }
    Temporary(const Temporary&) = delete;
    Temporary& operator=(const Temporary&) = delete;

private:
    static std::u8string number() {
        std::random_device random;
        const std::string s = std::to_string(random()) + std::to_string(random());
        return {s.begin(), s.end()};
    }
};
