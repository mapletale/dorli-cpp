// The book folder: the library's own copies of books, <author>/<file name>, and deleting the files they were made from.
//
// Nothing in the folder is ever replaced. A copy is read back and compared before the card learns about it, and
// compared once more before an original is deleted.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "archive.h"
#include "library.h"
#include "scan.h"
#include "translation.h"

namespace dorli {

// Where the copies are kept unless the user chooses another place.
Path default_book_folder();
// The folder where Dornix Library on this computer keeps its own copies; empty if there is none. Its files are not ours.
Path dornix_books();
// A name that every system accepts, or an empty string.
std::string safe_name(std::string_view name, std::size_t limit = 100);
// Is the file inside a calibre library?
bool in_calibre(const Path& file);

struct FoundBook {
    BookFile book;
    std::string facts;          // of the file beside it
};
// Reads books one after another; an archive with many of them is opened only once and stays open.
class BookSource {
public:
    // Nothing if the file is not there or has other contents.
    std::optional<BookFile> read(const Location& place, const std::string& sha);
    // From any place of this file of a card.
    std::optional<FoundBook> find(const Json& file);

private:
    std::optional<BookFile> read_member(const Location& place);

    std::string path_;
    std::optional<Zip> zip_;
    std::unordered_map<std::string, Zip::Item> members_;
};

// The file keeps its own name: for a text without a title inside, the name is where the facts come from.
struct CopyName {
    std::string folder, stem, end;          // end: with the dot
    std::string numbered(int n) const { return n == 1 ? stem : stem + " (" + std::to_string(n) + ")"; }
};
CopyName copy_name(const Json& card, const std::string& file);
struct StoredBook {
    Path path;
    bool fresh;                 // false: the same file was there already
};
// Writes the book into the folder without replacing anything, and reads it back. Throws DiskError.
StoredBook store_book(Disk& disk, const Path& root, const Json& card, const FoundBook& found, const std::string& sha);
Json own_location(const Path& path);

// The books that have a file, but none in the book folder; of these, or of the whole library.
std::vector<std::string> without_copy(Library& library);
std::vector<std::string> without_copy(Library& library, const std::vector<std::string>& ids);

// what: the title or the path. Returns false to stop.
using Steps = std::function<bool(const std::string& what, std::size_t done, std::size_t total)>;
using Failures = std::vector<std::pair<std::string, std::string>>;     // the title or the path, and the reason

struct CopyResult {
    std::vector<std::string> copied;
    Failures failed;
};
// What is copied stays if the user stops it. Throws DiskError if there is no point in going on: the disk is full.
CopyResult copy_books(Library& library, const std::vector<std::string>& ids, const Steps& steps = {});

// The files outside the book folder from which the books were copied.
class Originals {
public:
    // under: only the files in this folder, the book folder of before; it is tidied up after them.
    Originals(Library& library, const std::vector<std::string>& ids, Path under = {});

    std::vector<std::string> paths;                             // those that can be deleted
    std::int64_t size = 0;                                      // how much they take
    std::map<std::string, std::vector<std::string>> kept;       // reason -> those that cannot

    // Every file is compared with its copy first.
    void remove(const Steps& steps = {});
    std::size_t deleted = 0;
    Failures failed;

private:
    std::vector<std::pair<std::string, std::string>> books_of(const std::string& path);      // members and ids
    bool only_books(const std::string& path);
    std::string remove_one(const std::string& path);            // returns why it was not deleted

    Library& library_;
    Path under_;
};

// Deletes a copy together with its facts, and the folder of the author if nothing is left there.
void discard_copy(Disk& disk, const Path& path);
bool has_contents(const Path& path, const std::string& sha);

// Reasons in Originals::kept
inline constexpr const char* kept_calibre = to_translate("they belong to a calibre library, which needs them");
inline constexpr const char* kept_dornix = to_translate("they belong to Dornix Library, which needs them");
inline constexpr const char* kept_archive = to_translate("the archives hold other files too");
inline constexpr const char* kept_dlbook = to_translate(".dlbook files are kept: they hold notes");

}  // namespace dorli
