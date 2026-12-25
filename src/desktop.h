// What the program asks of the system around the terminal: the clipboard and other programs.
#pragma once

#include <optional>
#include <string>

#include "disk.h"

namespace dorli {

class Desktop {
public:
    virtual ~Desktop() = default;
    // Shows a file in the program that the user has for its kind. Returns false if there is none.
    virtual bool open(const Path& file) = 0;
    virtual bool copy(const std::string& text) = 0;
    virtual std::optional<std::string> paste() = 0;     // nothing if the clipboard cannot be read or has no text
};

class SystemDesktop : public Desktop {
public:
    bool open(const Path& file) override;
    bool copy(const std::string& text) override;
    std::optional<std::string> paste() override;
};

}  // namespace dorli
