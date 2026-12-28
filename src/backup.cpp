#include "backup.h"

#include <algorithm>
#include <set>
#include <unordered_set>

#include "dictionaries.h"
#include "sha256.h"
#include "times.h"
#include "translation.h"

namespace dorli {

namespace {

constexpr int backup_version = 1;
constexpr const char *head_name = "dorlib-backup.json", *library_name = "library/library.json";
constexpr const char *dictionaries_name = "library/dictionaries/", *dictionary_end = ".sqlite";
constexpr std::size_t max_json = std::size_t{64} << 20;

// Only a plain name: it becomes a file here.
bool is_dictionary_name(const std::string& name) {
    return name.ends_with(dictionary_end) && name.size() > std::string_view(dictionary_end).size() && !name.starts_with(".") &&
           std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 32 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos; });
}

LibraryError damaged(const std::string& what) { return LibraryError("damaged file: " + what); }

bool goes_on(const Watch& watch, std::size_t done, std::size_t total) { return !watch || watch(done, total); }

bool is_empty(Library& library) { return library.cards().ids().empty() && library.cards().removed_ids().empty(); }

// The library as it is now goes to a backup of its own first.
std::optional<Path> save_present(Library& library, const char* label, const Watch& watch) {
    if (is_empty(library)) return Path();
    std::string time = utc_now();
    std::erase_if(time, [](char c) { return c == '-' || c == ':'; });
    const Path folder = library.cards().root() / "backups";
    const std::string base = time + "-" + label;
    Path file = folder / (base + ".zip");
    for (int n = 2; file_exists(file); ++n) file = folder / (base + "-" + std::to_string(n) + ".zip");
    if (!back_up(library, file, watch)) return std::nullopt;
    return file;
}

std::int64_t number_of(const Json& data, const char* key) {
    const auto i = data.find(key);
    if (i == data.end() || !i->is_number_integer()) throw damaged(key);
    return i->get<std::int64_t>();
}

}  // namespace

namespace {

// An archive that grows on the disk, in large pieces.
class Growing {
public:
    Growing(Disk& disk, const Path& path) : disk_(disk), path_(path), zip_([this](std::string_view bytes) { take(bytes); }) {
        disk_.write(path_, "", false);
    }
    // The sum of the contents, to compare them with after all is written.
    void add(const std::string& name, std::string_view data, bool pack = true) {
        zip_.add(name, data, pack);
        written.emplace_back(name, sha256(data));
    }
    void finish() {
        zip_.finish();
        disk_.append(path_, part_, true);
    }
    std::vector<std::pair<std::string, std::string>> written;      // names and sums

private:
    void take(std::string_view bytes) {
        part_ += bytes;
        if (part_.size() < 1 << 20) return;
        disk_.append(path_, part_, false);
        part_.clear();
    }

    Disk& disk_;
    Path path_;
    std::string part_;
    ZipWriter zip_;
};

// Formats that are compressed already.
bool is_packed(const std::string& name) {
    const std::string format = format_of(name);
    for (const char* f : {"epub", "docx", "odt", "cbz", "cbr", "djvu", "azw3", "mobi"}) {
        if (format == f) return true;
    }
    return false;
}

constexpr const char* bad_disk = to_translate("the backup was written with errors; is the disk all right?");

}  // namespace

std::optional<BackupResult> back_up(Library& library, const Path& file, const Watch& watch, bool with_files) {
    library.commit();
    const Cards& cards = library.cards();
    BackupResult result;
    std::vector<std::pair<std::string, bool>> all;          // the id, is the book removed
    for (const std::string& id : with_files ? library.in_order_of_files(cards.ids()) : cards.ids()) all.emplace_back(id, false);
    for (const std::string& id : cards.removed_ids()) all.emplace_back(id, true);
    const Path dictionary_folder = cards.root() / "dictionaries";
    std::vector<std::pair<std::string, std::size_t>> dictionaries;      // names and sizes
    for (const Path& p : with_files ? list_files(dictionary_folder) : std::vector<Path>()) {
        const std::string name = utf8_of(p);
        if (!is_dictionary_name(name)) continue;
        try {
            const auto size = static_cast<std::size_t>(file_stamp(dictionary_folder / p).size);
            if (size <= Zip::max_unpacked) {
                dictionaries.emplace_back(name, size);
                continue;
            }
        } catch (const DiskError&) {
        }
        result.dictionaries_left_out.push_back(name);
    }
    // Counted in bytes of the books and dictionaries and 4 KB for a card; everything is written and read back.
    constexpr std::size_t card_size = 4096;
    std::size_t half = all.size() * card_size + (with_files ? static_cast<std::size_t>(library.total_size(cards.ids())) : 0);
    for (const auto& [name, size] : dictionaries) half += size;
    half = std::max<std::size_t>(1, half);
    std::size_t done = 0;
    const auto next = [&](std::size_t from) { return goes_on(watch, std::min(from + std::min(done, half), 2 * half), 2 * half); };

    Path unfinished = file;
    unfinished += ".part";
    Disk& disk = library.disk();
    const auto clean = [&] {
        try {
            disk.remove(unfinished);
        } catch (const DiskError&) {        // the first error is the one to tell
        }
    };
    bool stopped = false;
    try {
        disk.make_dirs(file.parent_path());
        Growing zip(disk, unfinished);
        zip.add(library_name, read_file(cards.root() / "library.json"));
        Json files = Json::object();
        std::unordered_set<std::string> known, used;
        BookSource source;
        const auto add_books = [&](const Json& card, bool removed) {
            for (const Json& f : card["files"]) {
                const auto& places = f["locations"];
                const std::string sha = f["sha256"];
                if (known.contains(sha)) continue;
                // Of a removed book, only the file that the library itself holds.
                if (removed && std::none_of(places.begin(), places.end(), [&](const Json& x) { return library.is_own(x["path"]); })) continue;
                const auto found = source.find(f);
                if (!found) {
                    if (!removed) result.missing.push_back(card_text(card, "title"));
                    continue;
                }
                const CopyName name = copy_name(card, found->book.name);
                int n = 1;
                while (!used.insert(fold(name.folder + "/" + name.numbered(n))).second) ++n;
                const std::string member = "files/" + name.folder + "/" + name.numbered(n);
                zip.add(member + name.end, found->book.data, !is_packed(found->book.name));
                if (!found->facts.empty() && name.end != ".opf") zip.add(member + ".opf", found->facts);
                known.insert(sha);
                append_key(files, sha, member + name.end);
                ++result.files;
                if (!removed) done += found->book.data.size();
            }
        };
        for (const auto& [id, removed] : all) {
            if (stopped = !next(0); stopped) break;
            done += card_size;
            if (!is_id(id)) continue;
            const Path from = removed ? cards.removed_file(id) : cards.card_file(id);
            std::string text;
            try {
                text = read_file(from);
            } catch (const DiskError&) {
                result.unread.push_back(utf8_of(from));
                continue;
            }
            zip.add(std::string("library/") + (removed ? "removed/" : "books/") + id + ".json", text);
            if (!removed) ++result.books;
            if (!with_files) continue;
            if (const auto card = removed ? cards.get_removed(id) : cards.get(id)) add_books(card->data, removed);
        }
        for (const auto& [name, size] : dictionaries) {
            if (stopped = stopped || !next(0); stopped) break;
            done += size;
            std::string data;
            try {
                data = read_file(dictionary_folder / path_of(name));
            } catch (const DiskError&) {
                result.dictionaries_left_out.push_back(name);
                continue;
            }
            zip.add(dictionaries_name + name, data);
        }
        if (!stopped) {
            zip.add(head_name, dump_json({{"dorlib_backup", backup_version},
                                          {"program", std::string("dorli-cpp ") + DORLI_VERSION},
                                          {"created", utc_now()},
                                          {"format", card_format},
                                          {"books", result.books},
                                          {"with_files", with_files},
                                          {"files", std::move(files)}}));
            zip.finish();
            result.size = file_stamp(unfinished).size;
            Zip written(Zip::OnDisk{unfinished});
            const auto items = written.items();
            if (items.size() != zip.written.size()) throw LibraryError(bad_disk);
            done = 0;
            for (std::size_t i = 0; !stopped && i < items.size(); ++i) {
                if (items[i].member != zip.written[i].first || sha256(written.read_item(items[i])) != zip.written[i].second) {
                    throw LibraryError(bad_disk);
                }
                done += std::max<std::size_t>(card_size, static_cast<std::size_t>(items[i].size));
                stopped = !next(half);
            }
        }
        if (!stopped) disk.replace(unfinished, file);
    } catch (const ZipError&) {
        clean();
        throw LibraryError(bad_disk);
    } catch (const std::exception&) {
        clean();
        throw;
    }
    if (stopped) {
        disk.remove(unfinished);
        return std::nullopt;
    }
    disk.sync_dir(file.parent_path());
    return result;
}

// ---------------------------------------------------------------- reading
OtherLibrary::OtherLibrary(const Path& path, Library& mine) {
    std::error_code e;
    if (!std::filesystem::is_directory(path, e)) {
        open_archive(path);
        return;
    }
    for (const Path& folder : {path, path / "library"}) {
        if (!std::filesystem::is_directory(folder / "books", e) || !file_exists(folder / "library.json")) continue;
        if (std::filesystem::equivalent(folder, mine.cards().root(), e)) throw LibraryError("this is the library that is open now");
        open_folder(folder);
        return;
    }
    throw LibraryError("there is no library in this folder");
}

void OtherLibrary::set_library(const std::string& text, const std::string& name) {
    auto data = parse_json(text);
    if (!data || !data->is_object()) throw damaged(name);
    if (number_of(*data, "format") > card_format) throw LibraryError("the library was made by a newer version of the program");
    library_ = std::move(*data);
}

void OtherLibrary::open_archive(const Path& file) {
    try {
        zip_.emplace(Zip::OnDisk{file});
        for (const Zip::Item& i : zip_->items()) members_.insert_or_assign(i.member, i);
        const auto head_item = members_.find(head_name), library_item = members_.find(library_name);
        if (head_item == members_.end()) throw LibraryError("this is not a backup of a library");
        const auto head = parse_json(zip_->read_item(head_item->second, max_json));
        if (!head || !head->is_object()) throw damaged(head_name);
        if (number_of(*head, "dorlib_backup") > backup_version) {
            throw LibraryError("the library was made by a newer version of the program");
        }
        if (library_item == members_.end()) throw damaged(library_name);
        set_library(zip_->read_item(library_item->second, max_json), library_name);
        if (const auto i = head->find("created"); i != head->end() && i->is_string()) created_ = *i;
        if (const auto i = head->find("files"); i != head->end() && i->is_object()) {
            for (const auto& [sha, member] : i->items()) {
                const auto item = member.is_string() ? members_.find(member.get<std::string>()) : members_.end();
                if (item == members_.end()) continue;
                files_[sha] = item->first;
                files_size_ += static_cast<std::int64_t>(std::min<std::uint64_t>(item->second.size, Zip::max_unpacked));
            }
        }
        with_files_ = !files_.empty();
    } catch (const ZipError& e) {
        throw damaged(e.what());
    }
    for (const char* folder : {"library/books/", "library/removed/"}) {
        const std::string begin = folder, end = ".json";
        const bool removed = begin != "library/books/";
        std::vector<std::pair<std::size_t, std::string>> found;
        for (auto i = members_.lower_bound(begin); i != members_.end() && i->first.starts_with(begin); ++i) {
            if (!i->first.ends_with(end)) continue;
            const std::string id = i->first.substr(begin.size(), i->first.size() - begin.size() - end.size());
            if (is_id(id)) found.emplace_back(i->second.index, id);
        }
        // As they lie in the archive: the books of one archive of the user are together there, see back_up().
        std::sort(found.begin(), found.end());
        for (auto& [index, id] : found) items_.push_back({std::move(id), removed});
        if (!removed) books_ = items_.size();
    }
    const std::string begin = dictionaries_name;
    for (auto i = members_.lower_bound(begin); i != members_.end() && i->first.starts_with(begin); ++i) {
        if (const std::string name = i->first.substr(begin.size()); is_dictionary_name(name)) dictionaries_.push_back(name);
    }
}

void OtherLibrary::open_folder(const Path& folder) {
    folder_ = folder;
    set_library(read_file(folder / "library.json"), utf8_of(folder / "library.json"));
    for (const bool removed : {false, true}) {
        for (const Path& name : list_files(folder / (removed ? "removed" : "books"))) {
            const std::string id = utf8_of(name.stem());
            if (name.extension() == ".json" && is_id(id)) items_.push_back({id, removed});
        }
        if (!removed) books_ = items_.size();
    }
    for (const Path& p : list_files(folder / "dictionaries")) {
        if (const std::string name = utf8_of(p); is_dictionary_name(name)) dictionaries_.push_back(name);
    }
}

std::string OtherLibrary::read_dictionary(const std::string& name) {
    if (!zip_) return read_file(folder_ / "dictionaries" / path_of(name));
    try {
        return zip_->read_item(members_.at(dictionaries_name + name));
    } catch (const ZipError& e) {
        throw damaged(e.what());
    }
}

std::string OtherLibrary::read(const Item& item) {
    const std::string folder = item.removed ? "removed" : "books", name = item.id + ".json";
    if (!zip_) return read_file(folder_ / folder / name);
    try {
        return zip_->read_item(members_.at("library/" + folder + "/" + name), max_json);
    } catch (const ZipError& e) {
        throw damaged(e.what());
    }
}

std::optional<Json> OtherLibrary::card(const Item& item) {
    std::optional<Json> data;
    try {
        data = parse_json(read(item));
    } catch (const DiskError&) {
    } catch (const LibraryError&) {
    }
    if (!data || !is_card(*data) || (*data)["id"] != item.id) return std::nullopt;
    if (const auto format = data->find("format"); format != data->end() && format->get<std::int64_t>() > card_format) return std::nullopt;
    mend(*data);
    return data;
}

std::optional<FoundBook> OtherLibrary::book(const std::string& sha) {
    const auto found = files_.find(sha);
    if (found == files_.end()) return std::nullopt;
    const std::string& member = found->second;
    try {
        FoundBook out{{member, zip_->read_item(members_.at(member))}, ""};
        if (sha256(out.book.data) != sha) return std::nullopt;
        const auto facts = members_.find(member.substr(0, std::min(member.rfind('.'), member.size())) + ".opf");
        if (facts != members_.end() && facts->first != member) {
            try {
                out.facts = zip_->read_item(facts->second, 1 << 22);
            } catch (const ZipError&) {     // the book itself is whole
            }
        }
        return out;
    } catch (const ZipError&) {
        return std::nullopt;
    }
}

// ---------------------------------------------------------------- bringing cards in
namespace {

// Takes the books of a card out of the archive, those that are not on this computer. Returns whether the card changed.
class Unpacking {
public:
    Unpacking(Library& library, OtherLibrary& other, const Path& folder) : library_(library), other_(other), folder_(folder) {}

    bool wanted() const { return other_.with_files() && !folder_.empty(); }
    bool fill(Json& card, std::vector<std::string>* missing) {
        bool changed = false, lost = false;
        for (Json& f : card["files"]) {
            const Json& places = f["locations"];
            if (std::any_of(places.begin(), places.end(), [&](const Json& x) { return is_here(x, f["sha256"]); })) continue;
            const auto found = other_.book(f["sha256"]);
            if (!found) {
                lost = true;
                continue;
            }
            const StoredBook stored = store_book(library_.disk(), folder_, card, *found, f["sha256"]);
            if (stored.fresh) written.push_back(stored.path);
            Json now = Json::array({own_location(stored.path)});
            for (const Json& x : places) {          // of a disk that is not connected now, or of the other computer
                if (!file_exists(path_of(x["path"].get<std::string>()))) now.push_back(x);
            }
            f["locations"] = std::move(now);
            changed = true;
        }
        if (lost && missing) missing->push_back(card_text(card, "title"));
        return changed;
    }
    std::vector<Path> written;

private:
    // Is the book still where the card says?
    bool is_here(const Json& place, const std::string& sha) {
        const Location l = location_of(place);
        try {
            const FileStamp stamp = file_stamp(path_of(l.path));
            if (stamp.size == l.size && stamp.time == l.time && stamp.regular) return true;
        } catch (const DiskError&) {
            return false;
        }
        return source_.read(l, sha).has_value();
    }

    Library& library_;
    OtherLibrary& other_;
    Path folder_;
    BookSource source_;
};

// They can be added again at any time, so nothing that is wrong with them stops the rest.
TakenDictionaries take_dictionaries(Library& library, OtherLibrary& other) {
    TakenDictionaries out;
    const Path folder = library.cards().root() / "dictionaries";
    std::set<std::string> here;
    for (const Path& p : list_files(folder)) here.insert(fold(utf8_of(p)));
    for (const std::string& name : other.dictionaries()) {
        if (!here.insert(fold(name)).second) continue;
        Disk& disk = library.disk();
        const Path part = folder / path_of(name + ".tmp");
        try {
            disk.make_dirs(folder);
            disk.write(part, other.read_dictionary(name), true);
            const Dictionary check(part);
            disk.replace(part, folder / path_of(name));
            disk.sync_dir(folder);
            ++out.fresh;
        } catch (const std::runtime_error&) {
            out.failed.push_back(name);
            try {
                disk.remove(part);
            } catch (const DiskError&) {        // the first error is the one that counts
            }
        }
    }
    return out;
}

// Folders of this computer and saved searches that are not here yet.
void take_settings(Library& library, const Json& other, ImportResult& result) {
    const auto text = [](const Json& data, const char* key) {
        const auto i = data.is_object() ? data.find(key) : data.end();
        return data.is_object() && i != data.end() && i->is_string() ? i->get<std::string>() : std::string();
    };
    const auto each = [&](const char* key, const auto& take) {
        const auto list = other.find(key);
        if (list == other.end() || !list->is_array()) return;
        for (const Json& item : *list) take(item);
    };
    each("folders", [&](const Json& f) {
        const std::string path = text(f, "path");
        std::error_code e;
        if (path.empty() || !std::filesystem::is_directory(path_of(path), e)) return;
        const auto mine = library.folders();
        const std::string whole = utf8_of(full_path(path_of(path)));
        if (std::any_of(mine.begin(), mine.end(), [&](const Folder& m) { return m.path == whole; })) return;
        const auto texts = f.find("texts");
        library.set_folder({path, texts == f.end() || *texts != false});
        ++result.folders;
    });
    each("virtual", [&](const Json& v) {
        const std::string name = text(v, "name"), query = text(v, "query");
        if (name.empty() || query.empty()) return;
        std::string free = name;
        for (int n = 2;; ++n) {
            const auto mine = library.virtual_libraries();
            const auto same = std::find_if(mine.begin(), mine.end(), [&](const auto& m) { return m.name == free; });
            if (same == mine.end()) break;
            if (same->query == query) return;
            free = name + " (" + std::to_string(n) + ")";
        }
        library.set_virtual({free, query});
        ++result.virtual_libraries;
    });
}

}  // namespace

ImportResult import_cards(Library& library, OtherLibrary& other, const Watch& watch, const Path& books) {
    ImportResult result;
    Unpacking unpacking(library, other, books);
    const auto saved = save_present(library, "before-import", watch);
    if (!saved) {
        result.whole = false;
        return result;
    }
    result.saved = *saved;
    const auto& items = other.items();
    const auto finish = [&] {
        result.files = unpacking.written.size();
        if (result.files > 0) library.set_book_folder(utf8_of(books));
        library.commit();
        library.disk().flush();
    };
    try {
        for (std::size_t n = 0; n < items.size(); ++n) {
            if (!goes_on(watch, n, items.size())) {
                result.whole = false;
                break;
            }
            auto card = other.card(items[n]);
            if (!card) {
                result.unread.push_back(items[n].id);
            } else if (items[n].removed) {
                library.take_removed(std::move(*card));
            } else {
                const Json files = (*card)["files"];
                const auto taken = library.take(std::move(*card), true);
                switch (taken) {
                    case Library::Taken::fresh: ++result.fresh; break;
                    case Library::Taken::changed: ++result.changed; break;
                    case Library::Taken::same: ++result.same; break;
                    case Library::Taken::removed: ++result.removed; break;
                }
                if (unpacking.wanted() && taken != Library::Taken::removed) {
                    if (const std::string id = library.find_sha(files[0]["sha256"]); !id.empty()) {
                        library.update(id, [&](Json& mine) { return unpacking.fill(mine, &result.missing); }, true);
                    }
                }
            }
            library.tick();
        }
        if (result.whole) take_settings(library, other.library(), result);
    } catch (const std::exception&) {
        try {
            finish();
        } catch (const std::exception&) {       // the first error is the one to tell
        }
        throw;
    }
    finish();
    if (result.whole) result.dictionaries = take_dictionaries(library, other);
    return result;
}

std::optional<RestoreResult> restore_cards(Library& library, OtherLibrary& other, const Watch& watch, const Path& books) {
    RestoreResult result;
    Unpacking unpacking(library, other, books);
    Disk& disk = library.disk();
    const Path staged = library.cards().restoring_dir();
#ifdef _WIN32
    constexpr bool each_durable = true;     // Disk::flush() can do nothing there
#else
    constexpr bool each_durable = false;
#endif
    const auto clear = [&] {
        std::error_code e;
        std::filesystem::remove_all(staged, e);
        if (e) throw DiskError(e, staged);
    };
    clear();
    const auto take_back = [&] {            // the books that came out of the archive
        for (const Path& path : unpacking.written) {
            try {
                discard_copy(disk, path);
            } catch (const DiskError&) {    // the first error is the one to tell
            }
        }
    };
    std::optional<Path> saved;
    try {
        for (const char* folder : {"books", "removed"}) disk.make_dirs(staged / folder);
        const auto& items = other.items();
        bool whole = true;
        for (std::size_t n = 0; n < items.size() && whole; ++n) {
            // Also a card that cannot be understood: nothing of a backup is thrown away.
            std::string text = other.read(items[n]);
            if (unpacking.wanted()) {
                if (auto card = other.card(items[n]); card && unpacking.fill(*card, items[n].removed ? nullptr : &result.missing)) {
                    text = dump_json(*card);
                }
            }
            disk.write(staged / (items[n].removed ? "removed" : "books") / (items[n].id + ".json"), text, each_durable);
            whole = goes_on(watch, n + 1, items.size());
        }
        // The book folder is a matter of this computer.
        Json library_file = other.library();
        for (const char* key : {"book_folder", "copy_books", "keep_originals"}) {
            const Json& mine = library.cards().library();
            library_file.erase(key);
            if (mine.contains(key)) library_file[key] = mine[key];
        }
        if (!unpacking.written.empty()) library_file["book_folder"] = utf8_of(books);
        disk.write(staged / "library.json", dump_json(library_file), true);
        if (whole) saved = save_present(library, "before-restore", watch);
        if (!saved) {
            take_back();
            clear();
            return std::nullopt;
        }
        disk.flush();
        for (const char* folder : {"books", "removed"}) disk.sync_dir(staged / folder);
        disk.write(staged / "ready", "", true);
        disk.sync_dir(staged);
    } catch (const std::exception&) {
        std::error_code e;
        std::filesystem::remove_all(staged, e);
        if (!e) take_back();                // else the next start may finish the restore, and needs them
        throw;
    }
    library.finish_restore();               // after an error the folder may hold the cards of before: it stays
    result.saved = *saved;
    result.files = unpacking.written.size();
    result.dictionaries = take_dictionaries(library, other);
    return result;
}

std::optional<Path> dornix_library() {
    Path folder = environment("DORLIB_DATA");
    if (folder.empty()) {
#ifdef _WIN32
        Path base = environment("APPDATA");
        if (base.empty()) base = home_dir();
        folder = base / "dorlib" / "library";
#else
        Path base = environment("XDG_DATA_HOME");
        if (base.empty()) base = home_dir() / ".local" / "share";
        folder = base / "dorlib";
#endif
    }
    if (!file_exists(folder / "library.json")) return std::nullopt;
    return full_path(folder);
}

}  // namespace dorli
