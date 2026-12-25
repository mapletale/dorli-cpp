#include "backup.h"

#include <algorithm>

#include "times.h"

namespace dorli {

namespace {

constexpr int backup_version = 1;
constexpr const char *head_name = "dorlib-backup.json", *library_name = "library/library.json";
constexpr std::size_t max_json = std::size_t{64} << 20;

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

std::optional<BackupResult> back_up(Library& library, const Path& file, const Watch& watch) {
    library.commit();
    const Cards& cards = library.cards();
    BackupResult result;
    std::vector<ZipFile> files = {{library_name, read_file(cards.root() / "library.json")}};
    const auto books = cards.ids(), removed = cards.removed_ids();
    const std::size_t count = books.size() + removed.size(), total = 3 * std::max<std::size_t>(count, 1);
    const auto add = [&](const char* folder, const std::string& id, const Path& from) {
        try {
            files.push_back({"library/" + std::string(folder) + "/" + id + ".json", read_file(from)});
        } catch (const DiskError&) {
            result.unread.push_back(utf8_of(from));
            return false;
        }
        return true;
    };
    std::size_t done = 0;
    for (const std::string& id : books) {
        if (!goes_on(watch, done++, total)) return std::nullopt;
        if (is_id(id) && add("books", id, cards.card_file(id))) ++result.books;
    }
    for (const std::string& id : removed) {
        if (!goes_on(watch, done++, total)) return std::nullopt;
        if (is_id(id)) add("removed", id, cards.removed_file(id));
    }
    files.push_back({head_name, dump_json({{"dorlib_backup", backup_version},
                                           {"program", std::string("dorli-cpp ") + DORLI_VERSION},
                                           {"created", utc_now()},
                                           {"format", card_format},
                                           {"books", result.books},
                                           {"with_files", false},
                                           {"files", Json::object()}})});
    Path unfinished = file;
    unfinished += ".part";
    Disk& disk = library.disk();
    bool stopped = false;
    try {
        {
            const std::string whole = make_zip(files, [&](double part) {
                goes_on(watch, count + static_cast<std::size_t>(part * static_cast<double>(count)), total);
            });
            result.size = static_cast<std::int64_t>(whole.size());
            disk.make_dirs(file.parent_path());
            disk.write(unfinished, whole, true);
        }
        {
            Zip written(Zip::OnDisk{unfinished});
            const auto items = written.items();
            bool good = items.size() == files.size();
            for (std::size_t i = 0; good && !stopped && i < items.size(); ++i) {
                good = items[i].member == files[i].name && written.read_item(items[i]) == files[i].data;
                stopped = !goes_on(watch, std::min(2 * count + i, total), total);
            }
            if (!good) throw LibraryError("the backup was written with errors; is the disk all right?");
        }
        if (!stopped) disk.replace(unfinished, file);
    } catch (const std::exception& e) {
        try {
            disk.remove(unfinished);
        } catch (const DiskError&) {        // the first error is the one to tell
        }
        if (dynamic_cast<const ZipError*>(&e)) throw LibraryError("the backup was written with errors; is the disk all right?");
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
        if (const auto i = head->find("with_files"); i != head->end()) with_files_ = *i == true;
    } catch (const ZipError& e) {
        throw damaged(e.what());
    }
    for (const char* folder : {"library/books/", "library/removed/"}) {
        const std::string begin = folder, end = ".json";
        const bool removed = begin != "library/books/";
        for (auto i = members_.lower_bound(begin); i != members_.end() && i->first.starts_with(begin); ++i) {
            if (!i->first.ends_with(end)) continue;
            const std::string id = i->first.substr(begin.size(), i->first.size() - begin.size() - end.size());
            if (is_id(id)) items_.push_back({id, removed});
        }
        if (!removed) books_ = items_.size();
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

// ---------------------------------------------------------------- bringing cards in
namespace {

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

ImportResult import_cards(Library& library, OtherLibrary& other, const Watch& watch) {
    ImportResult result;
    const auto saved = save_present(library, "before-import", watch);
    if (!saved) {
        result.whole = false;
        return result;
    }
    result.saved = *saved;
    const auto& items = other.items();
    const auto finish = [&] {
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
                switch (library.take(std::move(*card), true)) {
                    case Library::Taken::fresh: ++result.fresh; break;
                    case Library::Taken::changed: ++result.changed; break;
                    case Library::Taken::same: ++result.same; break;
                    case Library::Taken::removed: ++result.removed; break;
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
    return result;
}

std::optional<Path> restore_cards(Library& library, OtherLibrary& other, const Watch& watch) {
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
    std::optional<Path> saved;
    try {
        for (const char* folder : {"books", "removed"}) disk.make_dirs(staged / folder);
        const auto& items = other.items();
        bool whole = true;
        for (std::size_t n = 0; n < items.size() && whole; ++n) {
            // Also a card that cannot be understood: nothing of a backup is thrown away.
            disk.write(staged / (items[n].removed ? "removed" : "books") / (items[n].id + ".json"), other.read(items[n]), each_durable);
            whole = goes_on(watch, n + 1, items.size());
        }
        disk.write(staged / "library.json", dump_json(other.library()), true);
        if (whole) saved = save_present(library, "before-restore", watch);
        if (!saved) {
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
        throw;
    }
    library.finish_restore();
    return saved;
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
