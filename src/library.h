// The library: the cards of all the books and an index of them for the list, the search and the scans.
//
//     <data>/index.sqlite     built from the cards; it can be deleted at any time and is made again
//
// A book is recognized by the SHA-256 of its contents, never by its path. The files of books are only read.
#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "bookinfo.h"
#include "cards.h"
#include "search.h"
#include "sqlite.h"

namespace dorli {

// Where a book lies: a file, or a member of a ZIP archive.
struct Location {
    std::string path;
    std::string member;         // empty if the file itself is the book
    std::int64_t size = 0, time = 0;        // of the file, see FileStamp
    bool same_place(const Location& other) const { return path == other.path && member == other.member; }
};
Json to_json(const Location& location);
Location location_of(const Json& data);

// A field of a card: what the user has written, or else what the file says.
Json card_value(const Json& card, const std::string& field);
std::string card_text(const Json& card, const std::string& field);
std::vector<std::string> card_list(const Json& card, const std::string& field);
void set_card_value(Json& card, const std::string& field, const Json& value);
bool is_edited(const Json& card, const std::string& field);         // by the user
std::string sort_name(const Json& card);                            // "Tolstoy Leo, Kim Anna"
double percent_read(const Json& card);
std::vector<Location> locations_of(const Json& card);
// Returns false if nothing changes. An empty new name takes the tag away.
bool rename_tag(Json& card, const std::string& tag, const std::string& name);
bool add_tag(Json& card, const std::string& tag);
// Two lists of notes; of two versions of one note the later one stays.
void join_notes(Json& mine, const Json& theirs);

struct Folder {
    std::string path;
    bool texts = true;          // take TXT, HTML and MD too
};

class Library {
public:
    // Told now and then during long work.
    using Progress = std::function<void(std::size_t done, std::size_t total)>;

    // Throws LibraryError and DiskError.
    Library(Disk& disk, Path root, const Progress& progress = {});
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    Disk& disk() { return disk_; }
    Cards& cards() { return cards_; }
    // Names of card files that cannot be read. They are left as they are.
    const std::vector<std::string>& broken() const { return broken_; }

    // ---------------------------------------------------------- the list
    // The addresses of the rows stay valid until the book is removed.
    const std::map<std::string, Row>& rows() const { return rows_; }
    std::vector<const Row*> find(std::string_view query, Order order = Order::author, bool reverse = false) const;

    // ---------------------------------------------------------- folders to scan
    std::vector<Folder> folders() const;
    void set_folder(const Folder& folder);
    void drop_folder(const std::string& path);

    // ---------------------------------------------------------- the book folder, see bookfolder.h
    std::string book_folder() const;                // empty if it was never chosen
    std::optional<bool> copy_books() const;         // copy new books there? Nothing: the user was not asked yet
    bool keep_originals() const;                    // do not ask about deleting the files the copies were made from
    void set_book_folder(const std::string& path) { set_option("book_folder", path); }
    void set_copy_books(bool on) { set_option("copy_books", on); }
    void set_keep_originals(bool on) { set_option("keep_originals", on); }
    bool is_own(const std::string& path) const;     // is the file in the book folder?
    // Books were copied into the book folder, but now it is not there or empty: its disk is not connected. A new folder
    // in its place would hide the trouble and spread the books over two disks.
    bool is_disconnected();
    std::int64_t total_size(const std::vector<std::string>& ids);      // of the books, unpacked
    // The same books, those of one archive one after another: to open it again for each book of thousands takes hours.
    std::vector<std::string> in_order_of_files(std::vector<std::string> ids);

    // ---------------------------------------------------------- saved searches that work as separate libraries
    struct Virtual {
        std::string name, query;
    };
    std::vector<Virtual> virtual_libraries() const;
    // Adds one, or changes the one called old. Another one with the same name is replaced.
    void set_virtual(const Virtual& library, const std::string& old = "");
    void drop_virtual(const std::string& name);

    // ---------------------------------------------------------- books
    enum class Added { fresh, known, restored };
    struct AddResult {
        std::string id;
        Added how;
    };
    // A new book, or a new place of a known one, or a removed one that comes back with its card. In a hurry the card
    // of a new book is not brought to the medium at once: it can be made again. Call commit() in the end.
    // change(card, is it new) can add something before the card is saved.
    AddResult add(const BookInfo& info, const std::string& sha, std::int64_t size, const Location& location, bool hurry = false,
                  const std::function<void(Json&, bool)>& change = {});

    std::optional<Json> get(const std::string& id) const;
    // Reads the card again, lets change() edit it, and saves it; not if change() returns false. Returns the card.
    // Throws LibraryError if it cannot be read, DiskError if it cannot be written.
    Json update(const std::string& id, const std::function<bool(Json&)>& change, bool hurry = false);
    // The file has new contents: the card and the notes move over to them.
    void replace_contents(const std::string& id, const std::string& old_sha, const BookInfo& info, const std::string& sha,
                          std::int64_t size, const Location& location, const std::function<void(Json&, bool)>& change = {});
    // Takes the facts from the file again. What the user has written stays.
    void refresh(const std::string& id, const BookInfo& info, bool hurry = false);
    // The card is kept aside; the file of the book is not touched.
    void remove(const std::string& id);
    // False if there is no such removed card, or its book is in the library again.
    bool restore(const std::string& id);

    // A card from another library, see backup.h. What the user has here stays: the card of a book that is here only
    // fills the gaps, and the notes and tags of both sides are kept. A book that the user has removed stays removed.
    enum class Taken { fresh, changed, same, removed };
    Taken take(Json card, bool hurry = false);
    // The same for the card of a removed book. False if the library knows the book.
    bool take_removed(Json card);
    // Puts the library from Cards::restoring_dir() in the place of this one. All the rows are gone.
    void finish_restore(const Progress& progress = {});

    std::string find_sha(const std::string& sha);       // the id of the book, or an empty string
    // The books of which no file is left; all the others have one.
    void set_missing(const std::vector<std::string>& ids);

    // ---------------------------------------------------------- the index, for scans
    Database& index() { return *index_; }
    void commit();
    void tick();                // long work calls it after every book: commit() now and then

private:
    void open(const Progress& progress);
    void set_option(const char* name, Json value);
    std::string removed_id(const std::string& sha);     // of a removed book, or an empty string
    std::string free_id(const std::string& base) const;
    void open_index();
    void drop_index();
    void sync(const Progress& progress);
    void load();
    void unindex(const std::string& id);
    void put_index(const Json& card, std::optional<bool> missing = std::nullopt);
    void save(Card& card, bool hurry, std::optional<bool> missing = std::nullopt);

    Disk& disk_;
    Cards cards_;
    std::optional<Database> index_;
    std::map<std::string, Row> rows_;
    std::vector<std::string> broken_;
    std::optional<std::unordered_map<std::string, std::string>> removed_;      // SHA-256 -> id, made when it is needed
    std::chrono::steady_clock::time_point committed_{};
};

}  // namespace dorli
