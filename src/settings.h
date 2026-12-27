// The settings of the user, in settings.json.
#pragma once

#include <string>
#include <vector>

#include "disk.h"
#include "json.h"

namespace dorli {

struct Settings {
    std::string language = "en", theme = "modern";
    bool bold = false, key_bar = true, mouse = true;
    std::string sort = "author";
    bool sort_reverse = false;
    bool browser = true;            // the panel with tags, on the left of a wide window
    bool details = true;            // the panel with the selected book, on the right
    std::string virtual_library;    // the open one; empty: all the books
    bool justify = false;
    int page_width = 66;
    std::string pages = "auto";     // or "1", "2"
    std::string highlight = "yellow";
    bool online = false;            // the user knows what is sent to the sources of facts
    std::vector<std::string> sources_off = {};
    std::vector<std::string> dictionaries_off = {};
    std::string google_key;         // of the user, for Google Books

    // A file that is damaged or missing gives the usual settings.
    static Settings load(const Path& file);
    // Settings are not worth an error: returns false if they cannot be written.
    bool save(Disk& disk, const Path& file) const;

private:
    Json other_ = Json::object();   // what a newer version has written stays in the file
};

// Beside the library if DORLI_DATA is set, otherwise in the usual place of the system.
Path settings_file();

}  // namespace dorli
