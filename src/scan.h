// Finding books on the disk: in folders, in single files, in ZIP archives with several books.
//
// The files are only read. A file whose size and time did not change is not read again.
#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bookinfo.h"
#include "library.h"

namespace dorli {

// The contents of a book, and the name that tells its format. member is empty for a file that is not an archive.
struct BookFile {
    std::string name;
    std::string data;
};
// Throws DiskError and BookError.
BookFile read_book(const Path& path, const std::string& member = "");

// The facts of the book and of the file with facts beside it. Throws BookError.
BookInfo read_facts(const Path& path, const std::string& member, const BookFile& book);
// Calls visit() for every book in a file or in an archive until it returns true. Damaged members are left out.
void each_book(const Path& path, const std::function<bool(const std::string& member, const BookFile& book)>& visit);

// Does a scan open files with such a name? texts: TXT, HTML and MD too.
bool is_wanted(std::string_view name, bool texts = true);

class Scanner {
public:
    struct Problem {
        std::string path;           // of the file; for a member of an archive ": " and its name follow
        std::string reason;
    };
    // The contents of a file are different now. The user has to tell whether it is the same book, see resolve().
    struct Changed {
        std::string id, title;
        std::string old_sha, sha;
        BookInfo info;
        std::int64_t size;
        Location location;
        std::optional<Json> card;       // that came with the book in a DLBOOK file
    };
    struct Progress {
        std::string path;           // what is being read
        std::size_t done = 0;
        std::size_t total = 0;      // 0 while the folders are looked through
    };
    // Returns false to stop the scan. What was found so far stays, and the next scan goes on from there.
    using Watch = std::function<bool(const Progress&)>;

    explicit Scanner(Library& library) : library_(library) {}

    // Scans the folders of the library. Throws DiskError if a card cannot be written: a full disk stops the scan.
    void run(const Watch& watch = {});
    // Adds the books of one file that the user has pointed at. A removed book comes back. Throws BookError if there
    // cannot be a book in it, DiskError if the file cannot be read.
    void add_file(const Path& path);
    // keep: the card and the notes move over to the new contents; otherwise they are another book.
    void resolve(const Changed& change, bool keep);

    int added = 0, known = 0, restored = 0;
    std::size_t missing = 0;                // books of which no file is left
    std::vector<Problem> problems;
    std::vector<Changed> changed;
    std::vector<std::string> books;         // what was added or got a new version
    bool complete = false;

private:
    struct Stop {};
    struct Known {
        std::string sha, id;
        FileStamp stamp;
    };
    struct Rejected {
        FileStamp stamp;
        std::vector<Problem> problems;      // path has only what follows the path of the file
    };

    void walk(const Path& folder, bool texts, std::vector<Folder>& files, std::set<std::string>& seen, const Watch& watch);
    void load_known();
    void read_file_of(const std::string& path, bool texts, const std::function<void(const std::string&)>& tell, bool again);
    bool read_one(const std::string& path, const std::string& member, const std::string& name, const std::string& data,
                  const FileStamp& stamp, const std::optional<Json>& card);
    void forget(const std::string& id, const std::string& sha, const Location& place);
    void check_missing();
    void count(Library::Added how);

    Library& library_;
    bool by_hand_ = false;                  // add_file(): a book that is known already is reported too
    std::unordered_map<std::string, std::vector<FileStamp>> stamps_;       // of the files with known books
    std::unordered_set<std::string> unfinished_;
    std::unordered_map<std::string, Known> where_;                         // by the path, "\n" and the member
    std::unordered_map<std::string, std::vector<FileStamp>> removed_stamps_;
    std::unordered_set<std::string> removed_shas_;
    std::unordered_map<std::string, Rejected> rejected_;
    std::unordered_map<std::string, std::unordered_set<std::string>> read_;        // the members of the files read now
};

}  // namespace dorli
