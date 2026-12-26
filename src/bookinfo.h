// Facts about a book for its card, taken from the file without reading its text.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "disk.h"

namespace dorli {

struct BookInfo {
    std::string title;
    std::vector<std::string> authors;
    std::vector<std::string> sort;      // the same authors as "Surname Name"
    std::string series;
    std::string number;                 // in the series
    std::string year;
    std::string lang;
    std::string publisher;
    std::string isbn;
    std::vector<std::string> genres;
    std::vector<std::string> tags;      // only from calibre
    std::string annotation;
    int rating = 0;                     // only from calibre, 0 to 5
    std::string format;                 // "fb2", "epub", "docx", "odt", "html", "md", "txt" or one of is_external()
    bool drm = false;
};

// Throws BookError if the file is damaged or is not a book.
BookInfo read_info(std::string_view name, std::string_view data);

// Author, series and title guessed from a file name: "Author - Series 02 - Title.txt".
BookInfo info_from_name(std::string_view name);

// The file with facts next to a book: "<book>.opf" or, in a calibre library, metadata.opf. Empty if there is none.
Path sidecar_path(const Path& book);
// Takes the facts from that file. They win over what the book itself says; its subjects become tags.
void add_sidecar(std::string_view opf, BookInfo& info);

struct Picture {
    std::string extension;              // "jpg", "png", "gif", "bmp", "webp"
    std::string data;
};
std::optional<Picture> read_cover(std::string_view name, std::string_view data);

// "War and Peace.FB2" -> "fb2"
std::string format_of(std::string_view name);
// Books of this format get a card, but only another program can show them.
bool is_external(std::string_view format);
// "Leo Tolstoy" -> "Tolstoy Leo"; a name that already has a comma keeps its order.
std::string surname_first(std::string_view name);
// "eng" -> "en"; other codes and names stay as they are.
std::string language(std::string_view code);
// The readable name of a genre of FB2: "sf_history" -> "Alternative history".
std::string genre_name(std::string_view code);

}  // namespace dorli
