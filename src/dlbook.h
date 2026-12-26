// DLBOOK: a book in one file together with its card, notes and cover, in the form of Dornix Library.
//
// It is an ordinary ZIP archive:
//
//     dlbook.json   {"dlbook": 1, "program": ..., "book": the member with the book, "sha256": ...}
//     card.json     the card with bookmarks, highlights and comments, without the folders of its owner
//     book/<name>   the file of the book, not changed
//     cover.<ext>   if the book has one
//
// Such a file may come from anywhere, so everything read from it is checked.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "archive.h"
#include "bookinfo.h"
#include "json.h"

namespace dorli {

bool is_dlbook(std::string_view name);

// The contents of a new file. personal: also the place in the book, the status and the rating. Throws ZipError.
std::string make_dlbook(const Json& card, std::string_view name, std::string_view data, const std::optional<Picture>& cover, bool personal);

// The member with the book. Throws BookError.
Zip::Item dlbook_book(Zip& zip);
// Only what is known and well-formed. Throws BookError.
Json dlbook_card(Zip& zip);

// Adds what came with the book to the card of the library. fresh: the book was not there before. What the user has
// stays; the notes of both sides are kept.
void join_dlbook(Json& card, const Json& theirs, bool fresh);

}  // namespace dorli
