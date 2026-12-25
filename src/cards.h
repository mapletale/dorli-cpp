// The cards of the books: one JSON file for each, in the format of Dornix Library.
//
//     <data>/library.json          version of the format, folders, virtual libraries
//     <data>/books/<id>.json       the card, the reading place, notes
//     <data>/removed/<id>.json     cards of books taken out of the library
//     <data>/previous/<id>.json    the card before its last change
//     <data>/damaged/              cards as they were before wrong values in them were put right
//     <data>/drafts/               texts that are being typed, see drafts.h
//     <data>/backups/              the library as it was before cards were brought into it, see backup.h
//     <data>/restoring/            a library that is about to take the place of this one, see finish_restore()
//     <data>/open.lock             held by the running program
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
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
// Can it be the name of a card?
bool is_id(std::string_view id);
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

    std::vector<std::string> ids() const { return ids("books"); }
    // Nothing if there is no such card, or it is damaged, or a newer program has written it.
    std::optional<Card> get(const std::string& id) const { return get("books", id); }
    // Throws DiskError if it cannot be written; the old card is then still there. durable: see Disk::write().
    void save(Card& card, bool durable = true);

    // Books taken out of the library: their cards are kept aside.
    std::vector<std::string> removed_ids() const { return ids("removed"); }
    std::optional<Card> get_removed(const std::string& id) const { return get("removed", id); }
    void remove(const std::string& id);
    // The card gets back under this name; it must be free, see is_free().
    void restore(const std::string& id);
    // Forgets a removed card, after save() has put it back among the others.
    void forget_removed(const std::string& id) { disk_.remove(file("removed", id)); }
    // A removed card from another library. Its name is changed if there is one like it.
    void add_removed(Json card);
    // An empty file is what a power failure has left: there is no card in it.
    bool is_free(const std::string& id) const;

    Path card_file(const std::string& id) const { return file("books", id); }
    Path removed_file(const std::string& id) const { return file("removed", id); }
    Path removed_dir() const { return root_ / "removed"; }

    // Another library lies in this folder, whole, with a file "ready": it takes the place of this one. If the program
    // is stopped halfway, the next start goes on from the same point. After an error, for example when another program
    // holds a file in Windows, everything is moved back and DiskError is thrown.
    Path restoring_dir() const { return root_ / "restoring"; }
    void finish_restore();

private:
    void load_library();
    std::vector<std::string> ids(const char* folder) const;
    std::optional<Card> get(const char* folder, const std::string& id) const;
    Path file(const char* folder, const std::string& id) const { return root_ / folder / path_of(id + ".json"); }

    Disk& disk_;
    Path root_;
    FolderLock lock_;
    Json library_;
};

}  // namespace dorli
