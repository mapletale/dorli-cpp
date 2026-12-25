// The cards of the books: one JSON file for each, in the format of Dornix Library.
//
//     <data>/library.json          version of the format, folders, virtual libraries
//     <data>/books/<id>.json       the card, the reading place, notes
//     <data>/previous/<id>.json    the card before its last change
//     <data>/damaged/              cards as they were before wrong values in them were put right
//     <data>/drafts/               texts that are being typed, see drafts.h
//     <data>/open.lock             held by the running program
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "disk.h"
#include "json.h"

namespace dorli {

inline constexpr int card_format = 1;

class LibraryError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Card {
    Json data;
    bool mended = false;        // wrong values were put right; save() keeps the file as it was
    bool recovered = false;     // the file could not be read, and this is the previous card
};

// Enough structure to be shown and edited without surprises.
bool is_card(const Json& data);
// Puts right the values of a wrong type: a card may have been edited by hand. Returns whether there were any.
bool mend(Json& data);

class Cards {
public:
    // Opens the library or makes a new one. Throws LibraryError and DiskError.
    Cards(Disk& disk, Path root);

    const Path& root() const { return root_; }
    Path drafts_dir() const { return root_ / "drafts"; }
    const Json& library() const { return library_; }
    void save_library(const Json& library);

    std::vector<std::string> ids() const;
    // Nothing if there is no such card, or it is damaged, or a newer program has written it.
    std::optional<Card> get(const std::string& id) const;
    // Throws DiskError if it cannot be written; the old card is then still there.
    void save(Card& card);

private:
    Path file(const char* folder, const std::string& id) const { return root_ / folder / path_of(id + ".json"); }

    Disk& disk_;
    Path root_;
    FolderLock lock_;
    Json library_;
};

}  // namespace dorli
