#include "scan.h"

#include <algorithm>
#include <array>
#include <optional>

#include "archive.h"
#include "books.h"
#include "dlbook.h"
#include "sha256.h"
#include "text.h"
#include "unicode.h"

namespace dorli {

namespace {

namespace fs = std::filesystem;

constexpr std::int64_t max_size = Zip::max_unpacked;    // larger files are reported and not read into the memory
constexpr const char* too_large = "the file is too large";
constexpr const char* backup_sign = "dorlib-backup.json";      // an archive with it is a backup of a library

constexpr std::array<std::string_view, 4> book_ends = {".fb2", ".epub", ".docx", ".odt"};
// They get a card and are opened in other programs. In archives they are left alone, as in Dornix Library.
constexpr std::array<std::string_view, 10> external_ends = {".pdf", ".mobi", ".azw", ".azw3", ".prc", ".djvu", ".djv", ".cbz", ".cbr", ".chm"};
constexpr std::array<std::string_view, 2> external_text_ends = {".rtf", ".doc"};
constexpr std::array<std::string_view, 7> text_ends = {".txt", ".text", ".md", ".markdown", ".htm", ".html", ".xhtml"};

template <std::size_t N>
bool ends_with(const std::string& name, const std::array<std::string_view, N>& ends) {
    return std::any_of(ends.begin(), ends.end(), [&](std::string_view e) { return name.ends_with(e); });
}

std::string lower_name(std::string_view name) { return to_utf8(lower(from_utf8(name))); }
bool is_archive(std::string_view name) { return lower_name(name).ends_with(".zip") || is_dlbook(name); }

std::string place_key(const std::string& path, const std::string& member) { return path + "\n" + member; }

bool is_backup(const std::vector<Zip::Item>& items) {
    return std::any_of(items.begin(), items.end(), [](const Zip::Item& i) { return i.member == backup_sign; });
}

std::vector<Zip::Item> books_of(const std::vector<Zip::Item>& items, bool texts) {
    std::vector<Zip::Item> books, plain;
    for (const Zip::Item& i : items) {
        if (i.member.ends_with('/') || i.member.starts_with("__MACOSX/")) continue;
        const std::string low = lower_name(i.member);
        if (ends_with(low, book_ends)) books.push_back(i);
        if (low.ends_with(".txt") || low.ends_with(".text")) plain.push_back(i);
    }
    // Only plain texts: an archive with HTML or MD files is mostly a site or a program.
    return books.empty() && texts ? plain : books;
}

// The books of an archive. Throws BookError if it is a damaged DLBOOK file.
std::vector<Zip::Item> books_in(const std::string& path, Zip& zip, bool texts) {
    if (is_dlbook(path)) return {dlbook_book(zip)};
    return books_of(zip.items(), texts);
}

std::string reason_of(const DiskError& e) { return e.code().message(); }

std::function<void(Json&, bool)> joining(const std::optional<Json>& card) {
    if (!card) return {};
    return [&card](Json& mine, bool fresh) { join_dlbook(mine, *card, fresh); };
}

}  // namespace

bool is_wanted(std::string_view name, bool texts) {
    const std::string low = lower_name(name);
    return ends_with(low, book_ends) || ends_with(low, external_ends) || low.ends_with(".zip") ||
           is_dlbook(low) ||
           (texts && (ends_with(low, text_ends) || ends_with(low, external_text_ends)));
}

BookFile read_book(const Path& path, const std::string& member) {
    if (member.empty()) {
        if (file_stamp(path).size > max_size) throw BookError(too_large);
        return {utf8_of(path.filename()), read_file(path)};
    }
    try {
        Zip zip(Zip::OnDisk{path});
        for (const Zip::Item& item : zip.items()) {
            if (item.member == member) return {item.name, zip.read_item(item)};
        }
    } catch (const ZipTooLarge&) {
        throw BookError(too_large);
    } catch (const ZipError& e) {
        throw BookError(std::string("damaged file: ") + e.what());
    }
    throw BookError("the book is no longer in the archive");
}

BookInfo read_facts(const Path& path, const std::string& member, const BookFile& book) {
    BookInfo info = read_info(book.name, book.data);
    if (!member.empty()) return info;
    if (const Path more = sidecar_path(path); !more.empty()) {
        try {
            if (file_stamp(more).size <= 1 << 22) add_sidecar(read_file(more), info);
        } catch (const DiskError&) {        // the book itself has been read
        }
    }
    return info;
}

void each_book(const Path& path, const std::function<bool(const std::string&, const BookFile&)>& visit) {
    if (!is_archive(utf8_of(path))) {
        visit("", read_book(path));
        return;
    }
    try {
        Zip zip(Zip::OnDisk{path});
        for (const Zip::Item& item : books_in(utf8_of(path), zip, true)) {
            std::optional<std::string> data;
            try {
                data = zip.read_item(item);
            } catch (const ZipError&) {
            }
            if (data && visit(item.member, {item.name, std::move(*data)})) return;
        }
    } catch (const ZipError& e) {
        throw BookError(std::string("damaged file: ") + e.what());
    }
}

// ---------------------------------------------------------------- folders
void Scanner::walk(const Path& folder, bool texts, std::vector<Folder>& files, std::set<std::string>& seen, const Watch& watch) {
    std::error_code e;
    std::vector<std::pair<std::string, Path>> folders, names;
    for (fs::directory_iterator i(folder, e), end; !e && i != end; i.increment(e)) {
        const std::string name = utf8_of(i->path().filename());
        if (name.starts_with(".")) continue;
        std::error_code unknown;
        if (i->symlink_status(unknown).type() == fs::file_type::directory) {
            folders.emplace_back(name, i->path());
        } else if (is_wanted(name, texts) && !i->is_directory(unknown)) {   // links to folders are not followed
            names.emplace_back(name, i->path());
        }
    }
    if (e) problems.push_back({utf8_of(folder), e.message()});
    std::sort(names.begin(), names.end());
    std::sort(folders.begin(), folders.end());
    for (const auto& file : names) {
        std::string path = utf8_of(file.second);
        if (seen.insert(path).second) files.push_back({std::move(path), texts});
    }
    if (watch && !watch({utf8_of(folder), 0, 0})) throw Stop{};
    for (const auto& next : folders) walk(next.second, texts, files, seen, watch);
}

void Scanner::run(const Watch& watch) {
    std::vector<Folder> files;
    std::set<std::string> seen;
    try {
        for (const Folder& folder : library_.folders()) {
            const Path path = path_of(folder.path);
            std::error_code e;
            if (!fs::is_directory(path, e)) {
                problems.push_back({folder.path, "the folder is not available"});
                continue;
            }
            walk(path, folder.texts, files, seen, watch);
        }
        load_known();
        std::size_t done = 0;
        const auto tell = [&](const std::string& what) {
            if (watch && !watch({what, done, files.size()})) throw Stop{};
        };
        for (const Folder& file : files) {
            tell(file.path);
            read_file_of(file.path, file.texts, tell, false);
            ++done;
            library_.tick();
        }
        check_missing();
        complete = true;
    } catch (const Stop&) {
    }
    library_.commit();
    if (!books.empty()) library_.disk().flush();
}

void Scanner::load_known() {
    Database& db = library_.index();
    {
        Query q = db.query("SELECT path, member, size, time, sha, book FROM locations");
        while (q.next()) {
            const std::string path = q.text(0);
            const FileStamp stamp{q.number(2), q.number(3), true};
            auto& all = stamps_[path];
            if (std::find(all.begin(), all.end(), stamp) == all.end()) all.push_back(stamp);
            where_[place_key(path, q.text(1))] = {q.text(4), q.text(5), stamp};
        }
    }
    {
        Query q = db.query("SELECT path FROM unfinished");
        while (q.next()) unfinished_.insert(q.text(0));
    }
    {
        Query q = db.query("SELECT path, size, time, problems FROM rejected");
        while (q.next()) {
            Rejected r{{q.number(1), q.number(2), true}, {}};
            if (const auto found = parse_json(q.text(3))) {
                for (const Json& p : *found) r.problems.push_back({p[0], p[1]});
            }
            rejected_[q.text(0)] = std::move(r);
        }
    }
    for (const std::string& id : library_.cards().removed_ids()) {
        const auto card = library_.cards().get_removed(id);
        if (!card) continue;
        for (const Json& f : card->data["files"]) {
            removed_shas_.insert(f["sha256"].get<std::string>());
            for (const Json& x : f["locations"]) {
                const Location l = location_of(x);
                removed_stamps_[l.path].push_back({l.size, l.time, true});
            }
        }
    }
}

// ---------------------------------------------------------------- one file
// again: the file is read even if it has not changed.
void Scanner::read_file_of(const std::string& path, bool texts, const std::function<void(const std::string&)>& tell, bool again) {
    const Path file = path_of(path);
    FileStamp stamp;
    try {
        stamp = file_stamp(file);
    } catch (const DiskError& e) {
        problems.push_back({path, reason_of(e)});
        return;
    }
    if (!stamp.regular) return;             // a pipe or a device: reading it may never end
    if (!again) {
        const auto old = rejected_.find(path);
        if (old != rejected_.end()) {
            if (old->second.stamp == stamp) {
                for (const Problem& p : old->second.problems) problems.push_back({path + p.path, p.reason});
                return;
            }
        } else if (!unfinished_.contains(path)) {
            const auto books_there = stamps_.find(path);
            if (books_there != stamps_.end()) {
                if (books_there->second == std::vector{stamp}) return;
            } else if (const auto gone = removed_stamps_.find(path); gone != removed_stamps_.end()) {
                if (std::find(gone->second.begin(), gone->second.end(), stamp) != gone->second.end()) return;
            }
        }
    }

    Database& db = library_.index();
    std::vector<Problem> bad;
    std::unordered_set<std::string> members;
    bool pending = false;
    std::optional<Json> card;               // of a DLBOOK file: it comes with the book
    const auto read = [&](const std::string& member, const std::string& name, const std::string& data) {
        try {
            pending |= read_one(path, member, name, data, stamp, card);
        } catch (const BookError& e) {
            bad.push_back({member.empty() ? "" : ": " + name, e.what()});
        }
        library_.tick();
    };
    // Only reading is watched for errors of the disk here: a card that cannot be written stops the whole scan.
    if (!is_archive(path)) {
        members.insert("");
        std::optional<BookFile> book;
        try {
            book = read_book(file);
        } catch (const BookError& e) {
            bad.push_back({"", e.what()});
        } catch (const DiskError& e) {
            problems.push_back({path, reason_of(e)});
            return;
        }
        if (book) read("", book->name, book->data);
    } else {
        std::optional<Zip> zip;
        std::vector<Zip::Item> found;
        try {
            zip.emplace(Zip::OnDisk{file});
            if (!is_backup(zip->items())) found = books_in(path, *zip, texts);
            if (!found.empty() && is_dlbook(path)) card = dlbook_card(*zip);
        } catch (const BookError& e) {
            bad.push_back({found.empty() ? "" : ": " + found[0].name, e.what()});
            found.clear();
        } catch (const ZipError& e) {
            bad.push_back({"", std::string("damaged file: ") + e.what()});
        } catch (const DiskError& e) {
            problems.push_back({path, reason_of(e)});
            return;
        }
        if (found.size() > 1) {
            // Written before the first card: if the program is stopped now, the next scan goes on here.
            db.begin();
            (db.query("INSERT OR REPLACE INTO unfinished VALUES (?)") << path).run();
            library_.commit();
        }
        for (const Zip::Item& item : found) {
            if (!members.empty()) tell(path + ": " + item.name);
            members.insert(item.member);
            std::optional<std::string> data;
            try {
                data = zip->read_item(item);
            } catch (const ZipTooLarge&) {
                bad.push_back({": " + item.name, too_large});
            } catch (const ZipError& e) {
                bad.push_back({": " + item.name, e.what()});
            }
            if (data) read(item.member, item.name, *data);
        }
    }
    read_[path] = std::move(members);
    for (const Problem& p : bad) problems.push_back({path + p.path, p.reason});
    db.begin();
    (db.query("DELETE FROM unfinished WHERE path = ?") << path).run();
    (db.query("DELETE FROM rejected WHERE path = ?") << path).run();
    bool has_books = false;
    {
        Query q = db.query("SELECT 1 FROM locations WHERE path = ?");
        q << path;
        has_books = q.next();
    }
    if (!pending && (!bad.empty() || !has_books)) {
        Json reasons = Json::array();
        for (const Problem& p : bad) reasons.push_back({p.path, valid_utf8(p.reason)});
        (db.query("INSERT INTO rejected VALUES (?, ?, ?, ?)") << path << stamp.size << stamp.time << dump_json(reasons)).run();
    }
}

// Returns true if the contents have changed and the user has to decide.
bool Scanner::read_one(const std::string& path, const std::string& member, const std::string& name, const std::string& data,
                       const FileStamp& stamp, const std::optional<Json>& card) {
    const std::string sha = sha256(data);
    const Location here{path, member, stamp.size, stamp.time};
    const auto at = where_.find(place_key(path, member));
    const Known old = at != where_.end() ? at->second : Known{};
    const std::string owner = library_.find_sha(sha);
    // Nothing new: the rest of the archive had to be read.
    if (!owner.empty() && old.sha == sha && old.id == owner && old.stamp == stamp && !by_hand_) return false;
    if (owner.empty() && !by_hand_ && removed_shas_.contains(sha)) return false;    // the user has taken it out
    BookInfo info;
    if (owner.empty()) {
        info = read_facts(path_of(path), member, {name, data});
    }
    if (!old.id.empty() && old.sha != sha) {
        if (const auto before = library_.get(old.id)) {
            bool elsewhere = false;
            for (const Json& f : (*before)["files"]) {
                if (f["sha256"] != old.sha) continue;
                for (const Json& x : f["locations"]) {
                    const Location l = location_of(x);
                    // The library's own copy does not hide the question about a new version of the original.
                    elsewhere |= !l.same_place(here) && file_exists(path_of(l.path)) && (library_.is_own(path) || !library_.is_own(l.path));
                }
            }
            if (owner.empty() && !elsewhere) {
                std::string title = card_text(*before, "title");
                changed.push_back({old.id, title.empty() ? name : title, old.sha, sha, info,
                                   static_cast<std::int64_t>(data.size()), here, card});
                return true;
            }
            forget(old.id, old.sha, here);
        }
    }
    const auto [id, how] = library_.add(info, sha, static_cast<std::int64_t>(data.size()), here, true, joining(card));
    if (how != Library::Added::known) books.push_back(id);
    count(how);
    return false;
}

void Scanner::forget(const std::string& id, const std::string& sha, const Location& place) {
    if (!library_.get(id)) return;
    library_.update(
        id,
        [&](Json& card) {
            for (Json& f : card["files"]) {
                if (f["sha256"] != sha) continue;
                Json left = Json::array();
                for (const Json& x : f["locations"]) {
                    if (!location_of(x).same_place(place)) left.push_back(x);
                }
                f["locations"] = std::move(left);
            }
            return true;
        },
        true);
}

void Scanner::count(Library::Added how) {
    ++(how == Library::Added::fresh ? added : how == Library::Added::known ? known : restored);
}

// Marks the books whose files are gone; forgets the old places of files that were moved.
void Scanner::check_missing() {
    std::unordered_set<std::string> waiting, alive;
    for (const Changed& c : changed) waiting.insert(place_key(c.location.path, c.location.member));
    std::map<std::string, std::unordered_set<std::string>> dead;        // the places of a book that are no more
    std::unordered_map<std::string, bool> exists;
    {
        Query q = library_.index().query("SELECT path, member, book FROM locations");
        while (q.next()) {
            const std::string path = q.text(0), member = q.text(1);
            bool good = false;
            if (const auto read = read_.find(path); read != read_.end()) {
                good = read->second.contains(member);
            } else {
                const auto [known_path, fresh] = exists.try_emplace(path, false);
                if (fresh) known_path->second = file_exists(path_of(path));
                good = known_path->second;
            }
            if (good) {
                alive.insert(q.text(2));
            } else {
                dead[q.text(2)].insert(place_key(path, member));
            }
        }
    }
    const bool away = library_.is_disconnected();       // the copies there will be back
    for (const auto& [id, gone] : dead) {
        if (!alive.contains(id) || !library_.get(id)) continue;
        library_.update(
            id,
            [&, &places = gone](Json& card) {
                for (Json& f : card["files"]) {
                    Json left = Json::array();
                    for (const Json& x : f["locations"]) {
                        const Location l = location_of(x);
                        const std::string key = place_key(l.path, l.member);
                        if (!places.contains(key) || waiting.contains(key) || (away && library_.is_own(l.path))) left.push_back(x);
                    }
                    f["locations"] = std::move(left);
                }
                return true;
            },
            true);
        library_.tick();
    }
    std::vector<std::string> lost;
    for (const auto& row : library_.rows()) {
        if (!alive.contains(row.first)) lost.push_back(row.first);
    }
    library_.set_missing(lost);
    missing = lost.size();
}

void Scanner::resolve(const Changed& change, bool keep) {
    if (keep) {
        library_.replace_contents(change.id, change.old_sha, change.info, change.sha, change.size, change.location, joining(change.card));
        books.push_back(change.id);
        return;
    }
    forget(change.id, change.old_sha, change.location);
    const auto [id, how] = library_.add(change.info, change.sha, change.size, change.location, false, joining(change.card));
    books.push_back(id);
    count(how);
}

void Scanner::add_file(const Path& given) {
    const Path file = full_path(given);
    const std::string path = utf8_of(file);
    load_known();
    by_hand_ = true;
    file_stamp(file);                       // a missing file is an error for the caller
    if (!is_wanted(path)) throw BookError("this format is not supported yet");
    if (is_archive(path)) {
        try {
            if (is_backup(Zip(Zip::OnDisk{file}).items())) throw BookError("this is a backup of a library, not a book");
        } catch (const ZipError&) {         // the scan tells about it
        }
    }
    const std::size_t before = problems.size();
    read_file_of(path, true, [](const std::string&) {}, true);
    library_.commit();
    if (!books.empty()) library_.disk().flush();
    if (problems.size() == before && read_[path].empty()) problems.push_back({path, "no book inside the archive"});
}

}  // namespace dorli
