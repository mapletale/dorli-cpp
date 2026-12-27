// Copies of the library: a backup of the cards in one ZIP archive, and cards from such a copy or from another library.
//
// The archive is the one of Dornix Library, and each program reads the backups of the other:
//
//     dorlib-backup.json          {"dorlib_backup": 1, "program", "created", "format", "books", "with_files", "files"}
//     library/library.json        folders to scan, virtual libraries
//     library/books/<id>.json     the cards; library/removed/ has the cards of removed books
//     files/<author>/<name>       the books, if the user wants them, and <name>.opf with the facts that were next to them
//     library/dictionaries/       the dictionaries, if the books are there too
//
// What another library holds is only read.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "archive.h"
#include "bookfolder.h"
#include "library.h"

namespace dorli {

// Told about the work now and then; it stops if false is returned.
using Watch = std::function<bool(std::size_t done, std::size_t total)>;

struct BackupResult {
    std::size_t books = 0;
    std::int64_t size = 0;                  // of the archive
    std::size_t files = 0;                  // of books
    std::vector<std::string> unread;        // files of cards that the disk does not give
    std::vector<std::string> missing;       // titles of the books whose files were not found
    std::vector<std::string> dictionaries_left_out;     // too large for the archive, or the disk does not give them
};
// The file is complete and checked when this returns; until then an older file with its name stays as it was.
// Nothing if the work was stopped. Throws LibraryError and DiskError.
std::optional<BackupResult> back_up(Library& library, const Path& file, const Watch& watch = {}, bool with_files = false);

// A backup, or the folder of another library, opened for reading.
class OtherLibrary {
public:
    // A ZIP archive, or a folder with "books" in it or in its folder "library". Throws LibraryError and DiskError.
    OtherLibrary(const Path& path, Library& mine);

    struct Item {
        std::string id;
        bool removed;
    };
    const std::vector<Item>& items() const { return items_; }       // the books, then the removed ones
    std::size_t books() const { return books_; }
    const Json& library() const { return library_; }
    const std::string& created() const { return created_; }         // empty for a folder
    bool with_files() const { return with_files_; }                 // the archive has the books themselves too
    std::string read(const Item& item);
    // Nothing if it is damaged, or a newer program has written it.
    std::optional<Json> card(const Item& item);
    // A book of the archive by its SHA-256. Nothing if it is not there or damaged.
    std::optional<FoundBook> book(const std::string& sha);
    std::int64_t files_size() const { return files_size_; }         // of the books, unpacked
    const std::vector<std::string>& dictionaries() const { return dictionaries_; }      // names of their files
    std::string read_dictionary(const std::string& name);

private:
    void open_archive(const Path& file);
    void open_folder(const Path& folder);
    void set_library(const std::string& text, const std::string& name);

    std::optional<Zip> zip_;
    std::map<std::string, Zip::Item> members_;
    Path folder_;
    std::vector<Item> items_;
    std::size_t books_ = 0;
    Json library_;
    std::string created_;
    bool with_files_ = false;
    std::map<std::string, std::string> files_;                      // SHA-256 -> member
    std::int64_t files_size_ = 0;
    std::vector<std::string> dictionaries_;
};

// Dictionaries that came with the cards. Those that are here already stay as they are.
struct TakenDictionaries {
    std::size_t fresh = 0;
    std::vector<std::string> failed;        // damaged there, or there is no place for them here
};

struct ImportResult {
    std::size_t fresh = 0, changed = 0, same = 0;
    std::size_t removed = 0;                // books that the user has removed here: they stay removed
    std::size_t folders = 0, virtual_libraries = 0;
    std::size_t files = 0;                  // books taken out of the archive
    TakenDictionaries dictionaries;
    std::vector<std::string> missing;       // titles of the books that have no file here
    std::vector<std::string> unread;        // cards that are damaged there
    Path saved;                             // the backup of the library as it was; empty if there was nothing in it
    bool whole = true;                      // false if the work was stopped; what was taken stays
};
// Adds the cards to the library, see Library::take(). It can be done again at any time: nothing comes twice.
// books: the book folder for the files of an archive that has them. A book that is here already is not written again.
ImportResult import_cards(Library& library, OtherLibrary& other, const Watch& watch = {}, const Path& books = {});

struct RestoreResult {
    Path saved;                             // the backup of the library as it was; empty if there was nothing in it
    std::size_t files = 0;                  // books taken out of the archive
    TakenDictionaries dictionaries;
    std::vector<std::string> missing;       // titles of the books that have no file here
};
// Puts the other library in the place of this one. All the rows are gone after it. Until the end nothing is changed;
// nothing at all if the work was stopped, and then there is no result.
std::optional<RestoreResult> restore_cards(Library& library, OtherLibrary& other, const Watch& watch = {}, const Path& books = {});

// The folder where Dornix Library keeps its library, if there is one on this computer.
std::optional<Path> dornix_library();

}  // namespace dorli
