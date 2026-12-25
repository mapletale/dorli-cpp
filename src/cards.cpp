#include "cards.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace dorli {

namespace {

constexpr std::array<std::string_view, 10> fields = {"title", "authors", "series", "number", "year",
                                                     "lang", "publisher", "isbn", "genres", "annotation"};
constexpr std::array<std::string_view, 6> colors = {"yellow", "green", "blue", "pink", "orange", "purple"};

template <std::size_t N>
bool one_of(const std::array<std::string_view, N>& all, std::string_view what) {
    return std::find(all.begin(), all.end(), what) != all.end();
}

bool is_list_field(std::string_view name) { return name == "authors" || name == "genres" || name == "sort"; }

const Json* find(const Json& data, const char* key) {
    const auto i = data.find(key);
    return i == data.end() ? nullptr : &*i;
}

bool is_string(const Json& data, const char* key) {
    const Json* v = find(data, key);
    return v && v->is_string();
}

// A whole number of 64 bits with a sign.
bool is_number(const Json* v) {
    return v && v->is_number_integer() &&
           (!v->is_number_unsigned() || v->get<std::uint64_t>() <= static_cast<std::uint64_t>(INT64_MAX));
}

bool is_strings(const Json& v) {
    return v.is_array() && std::all_of(v.begin(), v.end(), [](const Json& x) { return x.is_string(); });
}

Json only_strings(const Json& v) {
    Json out = Json::array();
    if (v.is_array()) {
        for (const Json& x : v) {
            if (x.is_string()) out.push_back(x);
        }
    } else if (v.is_string() && !v.get_ref<const std::string&>().empty()) {
        out.push_back(v);
    }
    return out;
}

bool is_anchor(const Json* a) {
    if (!a || !a->is_object()) return false;
    for (const char* key : {"chapter", "block", "start"}) {
        if (!find(*a, key)) return false;
    }
    for (const char* key : {"chapter", "block", "start", "end", "parser"}) {
        if (const Json* v = find(*a, key); v && !is_number(v)) return false;
    }
    for (const char* key : {"exact", "prefix", "suffix"}) {
        if (const Json* v = find(*a, key); v && !v->is_string()) return false;
    }
    return true;
}

// Can the note be shown and edited? What it lacks is filled in.
bool mend_note(Json& n, bool bookmark, bool& changed) {
    if (!n.is_object() || !is_string(n, "id")) return false;
    if (bookmark) {
        if (!is_anchor(find(n, "place"))) return false;
    } else {
        const Json* parts = find(n, "parts");
        if (!parts || !parts->is_array() || parts->empty() ||
            !std::all_of(parts->begin(), parts->end(), [](const Json& a) { return is_anchor(&a); })) {
            return false;
        }
    }
    const auto text = [&](const char* key) {
        if (is_string(n, key)) return;
        n[key] = "";
        changed = true;
    };
    if (bookmark) {
        text("name");
    } else {
        text("color");
        text("comment");
        const std::string& color = n["color"].get_ref<const std::string&>();
        if (!color.empty() && !one_of(colors, color)) {
            n["color"] = std::string(colors[0]);
            changed = true;
        }
    }
    for (const char* key : {"created", "changed", "chapter"}) text(key);
    if (const Json* p = find(n, "percent"); !p || !p->is_number()) {
        n["percent"] = 0;
        changed = true;
    }
    return true;
}

Path prepared(Disk& disk, const Path& root) {
    disk.make_dirs(root);
    return root / "open.lock";
}

}  // namespace

bool is_card(const Json& data) {
    if (!data.is_object() || !is_string(data, "id")) return false;
    const Json *meta = find(data, "meta"), *edits = find(data, "edits"), *files = find(data, "files");
    if (!meta || !meta->is_object() || !edits || !edits->is_object()) return false;
    if (const Json* format = find(data, "format"); format && !is_number(format)) return false;
    if (!files || !files->is_array() || files->empty()) return false;
    return std::all_of(files->begin(), files->end(), [](const Json& f) {
        if (!f.is_object() || !is_string(f, "sha256")) return false;
        const Json* places = find(f, "locations");
        return places && places->is_array() && std::all_of(places->begin(), places->end(), [](const Json& x) {
            return x.is_object() && is_string(x, "path") && is_string(x, "member") && is_number(find(x, "size")) &&
                   is_number(find(x, "mtime"));
        });
    });
}

bool mend(Json& data) {
    bool changed = false;
    const auto put = [&](Json& where, const std::string& key, Json value) {
        where[key] = std::move(value);
        changed = true;
    };
    for (const char* part : {"meta", "edits"}) {
        Json& values = data[part];
        std::vector<std::string> names;
        for (const auto& item : values.items()) names.push_back(item.key());
        for (const std::string& name : names) {
            const Json v = values[name];
            if (is_list_field(name)) {
                if (!is_strings(v)) put(values, name, only_strings(v));
            } else if (one_of(fields, name) && !v.is_string()) {
                if (v.is_null() && std::string_view(part) == "edits") {
                    values.erase(name);
                    changed = true;
                } else {
                    put(values, name, v.is_number() ? Json(v.dump()) : Json(""));
                }
            }
        }
    }
    if (const Json* tags = find(data, "tags"); !tags || !is_strings(*tags)) {
        put(data, "tags", tags ? only_strings(*tags) : Json::array());
    }
    if (!is_string(data, "status")) put(data, "status", "new");
    for (const char* key : {"note", "added", "opened"}) {
        if (!is_string(data, key)) put(data, key, "");
    }
    if (const Json* r = find(data, "rating"); !is_number(r)) {
        put(data, "rating", 0);
    } else if (const auto n = r->get<std::int64_t>(); n < 0 || n > 5) {
        put(data, "rating", std::clamp<std::int64_t>(n, 0, 5));
    }
    if (const Json* p = find(data, "position"); !p || (!p->is_object() && !p->is_null())) {
        put(data, "position", nullptr);
    }
    for (const char* kind : {"bookmarks", "highlights"}) {
        const Json* found = find(data, kind);
        if (!found || !found->is_array()) {
            put(data, kind, Json::array());
            continue;
        }
        Json good = Json::array();
        bool altered = false;
        for (Json n : *found) {
            if (mend_note(n, std::string_view(kind) == "bookmarks", altered)) {
                good.push_back(std::move(n));
            } else {
                altered = true;
            }
        }
        if (altered) put(data, kind, std::move(good));
    }
    for (Json& f : data["files"]) {
        if (!is_string(f, "type")) put(f, "type", "");
        if (!is_number(find(f, "size"))) put(f, "size", 0);
    }
    return changed;
}

bool is_id(std::string_view id) {
    // It becomes the name of a file.
    return !id.empty() && id.size() <= 100 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_';
    });
}

Cards::Cards(Disk& disk, Path root) try : disk_(disk), root_(std::move(root)), lock_(prepared(disk, root_)) {
    finish_restore();
    disk_.make_dirs(root_ / "books");
    load_library();
    for (const char* folder : {"books", "removed", "previous", "drafts"}) {
        for (const Path& name : list_files(root_ / folder)) {
            if (is_leftover(name)) disk_.remove(root_ / folder / name);
        }
    }
} catch (const DiskError& e) {
    if (FolderLock::busy(e)) throw LibraryError("the library is already open in another window");
    throw;
}

void Cards::load_library() {
    const Path file = root_ / "library.json";
    if (!std::filesystem::exists(file)) {
        save_library({{"format", card_format}, {"folders", Json::array()}});
    } else {
        // What cannot be read is never written over.
        auto data = parse_json(read_file(file));
        if (!data || !data->is_object()) throw LibraryError("the file is damaged: " + utf8_of(file));
        const Json* format = find(*data, "format");
        if (!is_number(format) || format->get<std::int64_t>() > card_format) {
            throw LibraryError("the library was made by a newer version of the program");
        }
        library_ = std::move(*data);
    }
}

void Cards::finish_restore() {
    const Path staged = restoring_dir(), ready = staged / "ready";
    if (!file_exists(ready)) return;
    std::vector<std::pair<Path, Path>> moved;
    const auto move = [&](const Path& from, const Path& to) {
        disk_.replace(from, to);
        moved.emplace_back(from, to);
    };
    const auto put_aside = [&](const char* name) {
        if (!file_exists(root_ / name)) return;
        Path aside = staged / ("old-" + std::string(name));
        for (int n = 2; file_exists(aside); ++n) aside = staged / ("old-" + std::string(name) + "-" + std::to_string(n));
        move(root_ / name, aside);
    };
    try {
        put_aside("previous");              // of the cards that go away
        for (const char* name : {"books", "removed"}) {
            if (!file_exists(staged / name)) continue;          // it is in its place already
            put_aside(name);
            move(staged / name, root_ / name);
        }
        if (file_exists(staged / "library.json")) move(staged / "library.json", root_ / "library.json");
        disk_.sync_dir(root_);
    } catch (const DiskError&) {
        for (auto i = moved.rbegin(); i != moved.rend(); ++i) disk_.replace(i->second, i->first);
        disk_.remove(ready);
        throw;
    }
    load_library();
    disk_.remove(ready);
    std::error_code e;
    std::filesystem::remove_all(staged, e);
}

void Cards::add_removed(Json card) {
    const std::string base = card["id"];
    std::string id = base;
    for (int n = 2; file_exists(file("removed", id)); ++n) id = base + "-" + std::to_string(n);
    card["id"] = id;
    write_atomic(disk_, file("removed", id), dump_json(card));
}

void Cards::save_library(const Json& library) {
    write_atomic(disk_, root_ / "library.json", dump_json(library));
    library_ = library;
}

std::vector<std::string> Cards::ids(const char* folder) const {
    std::vector<std::string> out;
    for (const Path& name : list_files(root_ / folder)) {
        if (name.extension() == ".json") out.push_back(utf8_of(name.stem()));
    }
    return out;
}

std::optional<Card> Cards::get(const char* folder, const std::string& id) const {
    if (!is_id(id)) return std::nullopt;
    const auto read = [&](const char* from) -> std::optional<Json> {
        try {
            return parse_json(read_file(file(from, id)));
        } catch (const DiskError&) {
            return std::nullopt;
        }
    };
    std::error_code e;
    if (!std::filesystem::exists(file(folder, id), e)) return std::nullopt;
    const auto good = [&](const std::optional<Json>& data) { return data && is_card(*data) && (*data)["id"] == id; };
    Card card;
    std::optional<Json> data = read(folder);
    const auto newer = [](const std::optional<Json>& d) {
        const Json* format = d && d->is_object() ? find(*d, "format") : nullptr;
        return is_number(format) && format->get<std::int64_t>() > card_format;
    };
    if (newer(data)) return std::nullopt;
    if (!good(data)) {
        data = read("previous");
        if (!good(data)) return std::nullopt;
        card.recovered = true;
    }
    if (newer(data)) return std::nullopt;
    card.data = std::move(*data);
    card.mended = mend(card.data);
    return card;
}

void Cards::save(Card& card, bool durable) {
    const std::string id = card.data.value("id", "");
    if (!is_id(id) || !is_card(card.data)) throw LibraryError("not a card");
    const Path target = file("books", id);
    std::error_code e;
    if (std::filesystem::exists(target, e)) {
        if (card.mended || card.recovered) {
            // Something in the file was not understood: it stays, whatever it is.
            Path aside = file("damaged", id);
            for (int n = 2; std::filesystem::exists(aside, e); ++n) aside = file("damaged", id + "-" + std::to_string(n));
            write_atomic(disk_, aside, read_file(target));
        }
        if (!card.recovered) {
            const Path previous = file("previous", id);
            Path temporary = previous;
            temporary += ".tmp";
            disk_.make_dirs(previous.parent_path());
            disk_.remove(temporary);
            disk_.link(target, temporary);
            disk_.replace(temporary, previous);
        }
    }
    write_atomic(disk_, target, dump_json(card.data), durable);
    card.mended = card.recovered = false;
}

bool Cards::is_free(const std::string& id) const {
    std::error_code e;
    const Path path = file("books", id);
    return !std::filesystem::exists(path, e) || std::filesystem::file_size(path, e) == 0;
}

void Cards::remove(const std::string& id) {
    auto card = get(id);
    if (!card) throw LibraryError("the card cannot be read: " + utf8_of(file("books", id)));
    const auto same_book = [&](const Card& other) {
        for (const Json& a : card->data["files"]) {
            for (const Json& b : other.data["files"]) {
                if (a["sha256"] == b["sha256"]) return true;
            }
        }
        return false;
    };
    // Another book may have been removed under this name: a card keeps it when the contents of the file change.
    std::string aside = id;
    std::error_code e;
    for (int n = 2; std::filesystem::exists(file("removed", aside), e); ++n) {
        const auto other = get_removed(aside);
        if (other && same_book(*other)) break;
        aside = id + "-" + std::to_string(n);
    }
    disk_.make_dirs(root_ / "removed");
    if (aside == id && !card->recovered) {
        disk_.replace(file("books", id), file("removed", id));
        disk_.sync_dir(root_ / "removed");
        return;
    }
    card->data["id"] = aside;
    write_atomic(disk_, file("removed", aside), dump_json(card->data));
    disk_.remove(file("books", id));
}

void Cards::restore(const std::string& id) {
    disk_.replace(file("removed", id), file("books", id));
    disk_.sync_dir(root_ / "books");
}

}  // namespace dorli
