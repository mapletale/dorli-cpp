#include "bookfolder.h"

#include <algorithm>
#include <cerrno>
#include <optional>
#include <set>
#include <unordered_map>

#include "archive.h"
#include "backup.h"
#include "books.h"
#include "dlbook.h"
#include "regex.h"
#include "scan.h"
#include "sha256.h"

namespace dorli {

namespace {

namespace fs = std::filesystem;

constexpr const char* gone = "the file is missing or has changed";
constexpr int errors_in_a_row = 10;

bool goes_on(const Steps& steps, const std::string& what, std::size_t done, std::size_t total) {
    return !steps || steps(what, done, total);
}

bool is_full(const DiskError& e) {
#ifndef _WIN32
    if (e.code().value() == EDQUOT) return true;
#endif
    return e.code() == std::errc::no_space_on_device || e.code() == std::errc::read_only_file_system;
}

bool is_file(const Path& path) {
    std::error_code e;
    return fs::is_regular_file(path, e);
}

// Anything with this name, also a link that leads nowhere.
bool is_taken(const Path& path) {
    std::error_code e;
    const auto type = fs::symlink_status(path, e).type();
    return type != fs::file_type::not_found;
}

bool is_inside(const Path& path, const Path& folder) {
    if (folder.empty()) return false;
    const Path file = full_path(path), root = full_path(folder);
    return std::mismatch(root.begin(), root.end(), file.begin(), file.end()).first == root.end() && file != root;
}

// Reads books one after another; an archive with many of them is opened only once.
class Source {
public:
    std::optional<BookFile> read(const Location& place, const std::string& sha) {
        std::optional<BookFile> out;
        try {
            out = place.member.empty() ? read_book(path_of(place.path)) : read_member(place);
        } catch (const BookError&) {
        } catch (const ZipError&) {
        } catch (const DiskError&) {
        }
        if (out && sha256(out->data) != sha) out.reset();
        return out;
    }

private:
    std::optional<BookFile> read_member(const Location& place) {
        if (!zip_ || path_ != place.path) {
            zip_.reset();
            members_.clear();
            path_ = place.path;
            const Path file = path_of(path_);
            zip_.emplace(Zip::OnDisk{file});
            for (Zip::Item& i : zip_->items()) {
                const std::string member = i.member;
                members_.insert_or_assign(member, std::move(i));
            }
        }
        const auto item = members_.find(place.member);
        if (item == members_.end()) return std::nullopt;
        return BookFile{item->second.name, zip_->read_item(item->second)};
    }

    std::string path_;
    std::optional<Zip> zip_;
    std::unordered_map<std::string, Zip::Item> members_;
};

struct Found {
    BookFile book;
    std::string facts;          // of the file beside it
};

// A book from any of its places.
std::optional<Found> read_source(Source& source, const Json& file) {
    for (const Json& x : file["locations"]) {
        const Location place = location_of(x);
        auto book = source.read(place, file["sha256"]);
        if (!book) continue;
        Found out{std::move(*book), ""};
        if (place.member.empty()) {
            if (const Path more = sidecar_path(path_of(place.path)); !more.empty()) {
                try {
                    if (file_stamp(more).size <= 1 << 22) out.facts = read_file(more);
                } catch (const DiskError&) {        // the book itself has been read
                }
            }
        }
        return out;
    }
    return std::nullopt;
}

// Writes the book without replacing anything. The file keeps its own name: for a text without a title inside, the name
// is where the facts come from.
Path store(Disk& disk, const Path& root, const Json& card, const Found& found, const std::string& sha) {
    const std::string whole = sort_name(card), author = safe_name(whole.substr(0, whole.find(", ")), 60);
    const std::string name = found.book.name.substr(found.book.name.find_last_of("/\\") + 1);
    const std::size_t dot = name.rfind('.') == 0 ? name.npos : name.rfind('.');
    std::string stem = safe_name(name.substr(0, dot)), end = dot == name.npos ? "" : safe_name(name.substr(dot + 1), 10);
    if (stem.empty()) stem = "book";
    if (!end.empty()) end.insert(0, ".");
    const Path folder = root / path_of(author.empty() ? "Unknown" : author);
    Path path, facts;
    for (int n = 1;; ++n) {
        const std::string numbered = n == 1 ? stem : stem + " (" + std::to_string(n) + ")";
        path = folder / path_of(numbered + end);
        facts = folder / path_of(numbered + ".opf");
        if (is_file(path) && has_contents(path, sha)) return path;
        if (!is_taken(path) && !is_taken(facts)) break;
    }
    write_atomic(disk, path, found.book.data);
    if (!has_contents(path, sha)) {
        disk.remove(path);
        throw DiskError(std::make_error_code(std::errc::io_error), path);
    }
    if (!found.facts.empty()) write_atomic(disk, facts, found.facts);
    return path;
}

Json own_location(const Path& path) {
    const FileStamp stamp = file_stamp(path);
    return to_json(Location{utf8_of(path), "", stamp.size, stamp.time});
}

bool copy_one(Library& library, Source& source, const std::string& id, const Json& card, Failures& failed) {
    std::map<std::string, Path> made;
    for (const Json& f : card["files"]) {
        const auto& places = f["locations"];
        if (std::any_of(places.begin(), places.end(), [&](const Json& x) {
                const std::string path = x["path"];
                return library.is_own(path) && file_exists(path_of(path));
            })) {
            continue;
        }
        const auto found = read_source(source, f);
        if (!found) {
            if (!places.empty()) failed.emplace_back(places[0]["path"], gone);
            continue;
        }
        made[f["sha256"]] = store(library.disk(), path_of(library.book_folder()), card, *found, f["sha256"]);
    }
    if (made.empty()) return false;
    std::vector<std::pair<std::string, Json>> old;         // copies of the version that the user has replaced
    library.update(
        id,
        [&](Json& now) {
            for (Json& f : now["files"]) {
                if (const auto path = made.find(f["sha256"]); path != made.end()) {
                    const Json own = own_location(path->second);
                    Json places = Json::array({own});
                    for (const Json& x : f["locations"]) {
                        if (x["path"] != own["path"]) places.push_back(x);
                    }
                    f["locations"] = std::move(places);
                }
                if (const auto copies = f.find("old_copies"); copies != f.end()) {
                    const Json shas = f.value("previous", Json::array());
                    for (std::size_t i = 0; copies->is_array() && i < copies->size(); ++i) {
                        if ((*copies)[i].is_string()) old.emplace_back((*copies)[i].get<std::string>(), shas);
                    }
                    f.erase("old_copies");
                }
            }
            return true;
        },
        true);
    for (const auto& [path, shas] : old) {
        const Path file = path_of(path);
        const bool known = shas.is_array() && std::any_of(shas.begin(), shas.end(), [&, &name = file](const Json& sha) {
            return sha.is_string() && has_contents(name, sha.get<std::string>());
        });
        Query used = library.index().query("SELECT 1 FROM locations WHERE path = ?");
        used << path;
        if (!known || !library.is_own(path) || used.next()) continue;
        try {
            discard_copy(library.disk(), file);
        } catch (const DiskError&) {        // it only takes room
        }
    }
    return true;
}

}  // namespace

Path default_book_folder() {
    if (!environment("DORLI_DATA").empty()) return data_dir() / "files";
    return home_dir() / "Dorli Library";
}

Path dornix_books() {
    const auto library = dornix_library();
    if (!library) return {};
    try {
        const auto data = parse_json(read_file(*library / "library.json"));
        if (data && data->is_object()) {
            if (const auto folder = data->find("book_folder"); folder != data->end() && folder->is_string()) {
                return path_of(folder->get<std::string>());
            }
        }
    } catch (const DiskError&) {
    }
    return {};
}

std::string safe_name(std::string_view name, std::size_t limit) {
    static const Regex bad(R"([\\/:*?"<>|\x00-\x1f\x7f])"), spaces("[" DORLI_RE_S "]+");
    static const Regex reserved(R"(^(?:con|prn|aux|nul|com[0-9]|lpt[0-9])(?:\.|$))", "i");        // Windows does not allow them
    Text text = spaces.replace(bad.replace(nfc(from_utf8(printable(name))), U"_"), U" ");
    text = Text(strip(text)).substr(0, limit);
    while (to_utf8(text).size() > 2 * limit) text.pop_back();
    text = Text(strip(text, U" ."));
    return (reserved.test(text) ? "_" : "") + to_utf8(text);
}

bool has_contents(const Path& path, const std::string& sha) {
    try {
        return sha256(read_file(path)) == sha;
    } catch (const DiskError&) {
        return false;
    }
}

bool in_calibre(const Path& file) {
    for (Path folder = full_path(file).parent_path();; folder = folder.parent_path()) {
        if (is_file(folder / "metadata.db")) return true;
        if (folder == folder.parent_path()) return false;
    }
}

std::vector<std::string> without_copy(Library& library) {
    std::map<std::string, std::map<std::string, std::pair<bool, bool>>> books;      // id -> sha -> is it there, is there a copy
    {
        Query q = library.index().query("SELECT book, sha, path FROM locations");
        while (q.next()) {
            const std::string path = q.text(2);
            auto& [there, own] = books[q.text(0)][q.text(1)];
            if (own || !file_exists(path_of(path))) continue;
            there = true;
            own = library.is_own(path);
        }
    }
    std::vector<std::string> out;
    for (const auto& [id, files] : books) {
        if (std::any_of(files.begin(), files.end(), [](const auto& f) { return f.second.first && !f.second.second; })) out.push_back(id);
    }
    return out;
}

std::vector<std::string> without_copy(Library& library, const std::vector<std::string>& ids) {
    std::set<std::string> found;
    for (std::string& id : without_copy(library)) found.insert(std::move(id));
    std::vector<std::string> out;
    for (const std::string& id : ids) {
        if (found.erase(id)) out.push_back(id);
    }
    return out;
}

CopyResult copy_books(Library& library, const std::vector<std::string>& ids, const Steps& steps) {
    CopyResult result;
    Source source;
    const auto total = static_cast<std::size_t>(library.total_size(ids));
    std::size_t done = 0;
    int in_a_row = 0;
    try {
        for (const std::string& id : ids) {
            const auto card = library.get(id);
            if (!card) continue;
            const std::string title = card_text(*card, "title");
            if (!goes_on(steps, title, done, total)) break;
            try {
                if (copy_one(library, source, id, *card, result.failed)) result.copied.push_back(id);
                in_a_row = 0;
            } catch (const DiskError& e) {      // one book with a strange name must not stop the others
                if (is_full(e) || ++in_a_row == errors_in_a_row) throw;
                result.failed.emplace_back(title, e.code().message());
            }
            for (const Json& f : (*card)["files"]) done += static_cast<std::size_t>(std::max<std::int64_t>(0, f["size"].get<std::int64_t>()));
            library.tick();
        }
    } catch (const std::exception&) {
        library.commit();
        throw;
    }
    library.commit();
    return result;
}

void discard_copy(Disk& disk, const Path& path) {
    disk.remove(path);
    Path facts = path;
    facts.replace_extension(".opf");
    if (is_file(facts)) disk.remove(facts);
    std::error_code e;
    if (fs::is_empty(path.parent_path(), e) && !e) {
        try {
            disk.remove(path.parent_path());
        } catch (const DiskError&) {        // an empty folder does no harm
        }
    }
}

// ---------------------------------------------------------------- the originals
Originals::Originals(Library& library, const std::vector<std::string>& ids, Path under) : library_(library), under_(std::move(under)) {
    const Path dornix = dornix_books();
    std::map<Path, bool> calibre;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        const auto card = library.get(id);
        if (!card) continue;
        for (const Location& place : locations_of(*card)) {
            const Path file = path_of(place.path);
            if (seen.contains(place.path) || library.is_own(place.path) || !is_file(file)) continue;
            if (!under_.empty() && !is_inside(file, under_)) continue;
            seen.insert(place.path);
            const auto [known, fresh] = calibre.try_emplace(file.parent_path(), false);
            if (fresh) known->second = in_calibre(file);
            const char* why = nullptr;
            if (known->second) {
                why = kept_calibre;
            } else if (is_inside(file, dornix)) {
                why = kept_dornix;
            } else if (is_dlbook(place.path)) {
                why = kept_dlbook;
            } else if (!place.member.empty() && !only_books(place.path)) {
                why = kept_archive;
            }
            if (why) {
                kept[why].push_back(place.path);
                continue;
            }
            paths.push_back(place.path);
            size += file_stamp(file).size;
        }
    }
}

std::vector<std::pair<std::string, std::string>> Originals::books_of(const std::string& path) {
    std::vector<std::pair<std::string, std::string>> out;
    Query q = library_.index().query("SELECT DISTINCT member, book FROM locations WHERE path = ?");
    q << path;
    while (q.next()) out.emplace_back(q.text(0), q.text(1));
    return out;
}

// Is everything in the archive in the library?
bool Originals::only_books(const std::string& path) {
    std::set<std::string> known;
    for (const auto& book : books_of(path)) known.insert(book.first);
    try {
        const Path file = path_of(path);
        const Zip zip(Zip::OnDisk{file});
        const auto items = zip.items();
        std::set<std::string> names;
        for (const Zip::Item& i : items) {
            if (i.member.ends_with('/')) continue;
            // Of two members with one name only one can be in the library.
            if (!known.contains(i.member) || !names.insert(i.member).second) return false;
        }
        return !names.empty();
    } catch (const ZipError&) {
        return false;
    } catch (const DiskError&) {
        return false;
    }
}

void Originals::remove(const Steps& steps) {
    try {
        for (std::size_t n = 0; n < paths.size() && goes_on(steps, paths[n], n, paths.size()); ++n) {
            std::string why;
            try {
                why = remove_one(paths[n]);
            } catch (const DiskError& e) {
                why = e.code().message();
            } catch (const LibraryError& e) {
                why = e.what();
            }
            if (why.empty()) {
                ++deleted;
            } else {
                failed.emplace_back(paths[n], why);
            }
            library_.tick();
        }
    } catch (const std::exception&) {
        library_.commit();
        throw;
    }
    library_.commit();
}

std::string Originals::remove_one(const std::string& path) {
    const Path file = path_of(path);
    const auto books = books_of(path);
    std::set<std::string> ids;
    {
        Source source;                      // closed before the file is deleted
        for (const auto& [member, id] : books) {
            const Location here{path, member};
            const auto card = library_.get(id);
            if (!card) return gone;
            const Json* found = nullptr;
            for (const Json& f : (*card)["files"]) {
                const auto& places = f["locations"];
                if (std::any_of(places.begin(), places.end(), [&](const Json& x) { return location_of(x).same_place(here); })) found = &f;
                if (found) break;
            }
            if (!found) return gone;
            const std::string sha = (*found)["sha256"];
            const auto& places = (*found)["locations"];
            const bool safe = std::any_of(places.begin(), places.end(), [&](const Json& x) {
                const std::string copy = x["path"];
                std::error_code e;
                if (!library_.is_own(copy) || !x["member"].get_ref<const std::string&>().empty()) return false;
                const bool same_file = std::filesystem::equivalent(path_of(copy), file, e);
                return !same_file && !e && has_contents(path_of(copy), sha);
            });
            if (!safe) return "there is no good copy in the book folder";
            if (!source.read(here, sha)) return gone;
            ids.insert(id);
        }
    }
    const bool archive = std::any_of(books.begin(), books.end(), [](const auto& b) { return !b.first.empty(); });
    if (ids.empty() || (archive && !only_books(path)) || library_.is_own(path)) return gone;
    // The cards that know the copies are on the medium for sure before the original goes.
    for (const std::string& id : ids) library_.update(id, [](Json&) { return true; });
    if (under_.empty()) {
        library_.disk().remove(file);
    } else {
        discard_copy(library_.disk(), file);
    }
    for (const std::string& id : ids) {
        library_.update(
            id,
            [&](Json& card) {
                for (Json& f : card["files"]) {
                    Json left = Json::array();
                    for (const Json& x : f["locations"]) {
                        if (x["path"] != path) left.push_back(x);
                    }
                    f["locations"] = std::move(left);
                }
                return true;
            },
            true);
    }
    return "";
}

}  // namespace dorli
