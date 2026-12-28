#include "library.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "assessment.h"
#include "text.h"
#include "times.h"

namespace dorli {

namespace {

// It has to grow when the tables change, and when the program begins to read new kinds of files: those that could
// not be read before are tried again then.
constexpr int index_version = 1;
constexpr std::array<std::string_view, 10> fields = {"title", "authors", "series", "number", "year",
                                                     "lang", "publisher", "isbn", "genres", "annotation"};
constexpr std::chrono::seconds commit_every{1};

constexpr const char* schema = R"(
CREATE TABLE books(id TEXT PRIMARY KEY, title TEXT, authors TEXT, sort TEXT, series TEXT, number TEXT, year TEXT,
  format TEXT, percent REAL, status TEXT, rating INTEGER, added TEXT, opened TEXT, missing INTEGER, drm INTEGER,
  search TEXT, tags TEXT, genres TEXT, lang TEXT, publisher TEXT, isbn TEXT, note TEXT, files TEXT, notes INTEGER,
  comments TEXT, ai INTEGER, fame INTEGER, age TEXT, author_key TEXT, series_key TEXT, title_key TEXT, number_key REAL,
  card_time INTEGER, card_size INTEGER);
CREATE TABLE files(sha TEXT PRIMARY KEY, book TEXT, size INTEGER);
CREATE TABLE locations(path TEXT, member TEXT, size INTEGER, time INTEGER, sha TEXT, book TEXT);
CREATE INDEX location_path ON locations(path);
CREATE INDEX location_book ON locations(book);
CREATE INDEX file_book ON files(book);
CREATE TABLE rejected(path TEXT PRIMARY KEY, size INTEGER, time INTEGER, problems TEXT);
CREATE TABLE unfinished(path TEXT PRIMARY KEY);
)";

bool is_field(std::string_view name) { return std::find(fields.begin(), fields.end(), name) != fields.end(); }
bool is_list(std::string_view name) { return name == "authors" || name == "genres" || name == "tags"; }

std::string joined(const std::vector<std::string>& parts, std::string_view between) {
    std::string out;
    for (const std::string& p : parts) {
        if (&p != &parts.front()) out += between;
        out += p;
    }
    return out;
}

std::string file_name(const std::string& path) {
#ifdef _WIN32
    const std::size_t slash = path.find_last_of("/\\");
#else
    const std::size_t slash = path.rfind('/');
#endif
    return slash == path.npos ? path : path.substr(slash + 1);
}

std::string text_of(const Json& data, const char* key) {
    const auto i = data.find(key);
    return i != data.end() && i->is_string() ? i->get<std::string>() : std::string();
}

Row row_of(const Json& card) {
    Row r;
    r.id = card["id"];
    r.title = printable(card_text(card, "title"));
    r.authors = printable(joined(card_list(card, "authors"), ", "));
    r.sort = printable(sort_name(card));
    r.series = printable(card_text(card, "series"));
    r.number = printable(card_text(card, "number"));
    r.year = printable(card_text(card, "year"));
    r.format = printable(text_of(card["files"][0], "type"));
    r.percent = percent_read(card);
    r.status = printable(text_of(card, "status"));
    r.rating = card["rating"].get<int>();
    r.added = printable(text_of(card, "added"));
    r.opened = printable(text_of(card, "opened"));
    std::vector<std::string> names;
    for (const Json& f : card["files"]) {
        if (const auto drm = f.find("drm"); drm != f.end() && drm->is_boolean() && drm->get<bool>()) r.drm = true;
        for (const Json& l : f["locations"]) {
            const Location at = location_of(l);
            names.push_back(file_name(at.member.empty() ? at.path : at.member));
        }
    }
    r.files = printable(joined(names, "\n"));
    const auto tags = card_list(card, "tags"), genres = card_list(card, "genres");
    r.tags = printable(joined(tags, "\n"));
    r.genres = printable(joined(genres, "\n"));
    r.search = fold(printable(r.title + "\n" + r.authors + "\n" + r.series + "\n" + joined(tags, " ") + "\n" +
                          joined(genres, " ") + "\n" + r.files));
    r.lang = printable(card_text(card, "lang"));
    r.publisher = printable(card_text(card, "publisher"));
    r.isbn = printable(card_text(card, "isbn"));
    r.note = printable(text_of(card, "note"));
    std::vector<std::string> comments;
    for (const Json& n : card["bookmarks"]) comments.push_back(text_of(n, "name") + "\n" + text_of(n["place"], "exact"));
    for (const Json& n : card["highlights"]) {
        std::vector<std::string> parts;
        for (const Json& a : n["parts"]) parts.push_back(text_of(a, "exact"));
        comments.push_back(text_of(n, "comment") + "\n" + joined(parts, "\n"));
    }
    r.notes = static_cast<int>(comments.size());
    r.comments = printable(joined(comments, "\n"));
    if (const auto a = card.find("assessment"); a != card.end() && a->is_object()) {
        r.ai = opinion(*a, "score", 1, 10).value_or(0);
        r.fame = opinion(*a, "fame", 1, 5).value_or(0);
        if (const auto age = opinion(*a, "age", 0, 21)) r.age = std::to_string(*age);
    }
    set_keys(r);
    return r;
}

Json meta_of(const BookInfo& i) {
    return {{"title", i.title},   {"authors", i.authors},     {"series", i.series}, {"number", i.number},
            {"year", i.year},     {"lang", i.lang},           {"publisher", i.publisher}, {"isbn", i.isbn},
            {"genres", i.genres}, {"annotation", i.annotation}, {"sort", i.sort}};
}

Json new_card(const BookInfo& info, const std::string& sha, std::int64_t size, const Location& location) {
    return {{"format", card_format},
            {"id", sha.substr(0, 32)},
            {"added", utc_now()},
            {"opened", ""},
            {"meta", meta_of(info)},
            {"edits", Json::object()},
            {"status", "new"},
            {"rating", info.rating},
            {"tags", info.tags},
            {"note", ""},
            {"files", Json::array({Json{{"sha256", sha},
                                        {"size", size},
                                        {"type", info.format},
                                        {"drm", info.drm},
                                        {"locations", Json::array({to_json(location)})}}})},
            {"position", nullptr},
            {"bookmarks", Json::array()},
            {"highlights", Json::array()},
            {"corrections", Json::array()}};
}

// Is there anything in the card that the file of the book does not have? Such a card is never saved in a hurry.
bool is_precious(const Json& card) {
    const auto filled = [&](const char* key) {
        const auto i = card.find(key);
        return i != card.end() && !i->is_null() && !i->empty();
    };
    return !card["edits"].empty() || !card["tags"].empty() || !text_of(card, "note").empty() || card["rating"] != 0 ||
           text_of(card, "status") != "new" || !text_of(card, "opened").empty() || filled("position") || filled("bookmarks") ||
           filled("highlights") || filled("corrections") || filled("assessment");
}

void add_location(Json& card, const std::string& sha, const Location& location) {
    for (Json& f : card["files"]) {
        if (f["sha256"] != sha) continue;
        Json& places = f["locations"];
        const auto same = std::find_if(places.begin(), places.end(),
                                       [&](const Json& x) { return location_of(x).same_place(location); });
        if (same != places.end()) {
            *same = to_json(location);
        } else {
            places.push_back(to_json(location));
        }
    }
}

const std::string select_rows =
    "SELECT id, title, authors, sort, series, number, year, format, percent, status, rating, added, opened, missing, drm, "
    "search, tags, genres, lang, publisher, isbn, note, files, notes, comments, ai, fame, age, author_key, series_key, "
    "title_key, number_key FROM books";

}  // namespace

// ---------------------------------------------------------------- cards
Json to_json(const Location& l) { return {{"path", l.path}, {"member", l.member}, {"size", l.size}, {"mtime", l.time}}; }

Location location_of(const Json& data) { return {data["path"], data["member"], data["size"], data["mtime"]}; }

Json card_value(const Json& card, const std::string& field) {
    for (const char* part : {"edits", "meta"}) {
        const Json& values = card[part];
        if (const auto i = values.find(field); i != values.end()) return *i;
    }
    if (const auto i = card.find(field); i != card.end()) return *i;
    return is_list(field) ? Json::array() : Json("");
}

std::string card_text(const Json& card, const std::string& field) {
    const Json v = card_value(card, field);
    return v.is_string() ? v.get<std::string>() : std::string();
}

std::vector<std::string> card_list(const Json& card, const std::string& field) {
    std::vector<std::string> out;
    const Json v = card_value(card, field);
    if (v.is_array()) {
        for (const Json& x : v) {
            if (x.is_string()) out.push_back(x);
        }
    }
    return out;
}

void set_card_value(Json& card, const std::string& field, const Json& value) {
    if (!is_field(field)) {
        card[field] = value;
        return;
    }
    const auto told = card["meta"].find(field);
    if (told != card["meta"].end() && *told == value) {
        card["edits"].erase(field);
    } else {
        card["edits"][field] = value;
    }
}

std::string sort_name(const Json& card) {
    std::vector<std::string> names;
    if (card["edits"].contains("authors")) {
        for (const auto& a : card_list(card, "authors")) names.push_back(surname_first(a));
    } else {
        const Json& meta = card["meta"];
        for (const char* key : {"sort", "authors"}) {
            if (names.empty() && meta.contains(key) && meta[key].is_array()) names = meta[key].get<std::vector<std::string>>();
        }
    }
    return joined(names, ", ");
}

double percent_read(const Json& card) {
    const Json& place = card["position"];
    if (!place.is_object() || !place.contains("percent") || !place["percent"].is_number()) return 0;
    const double n = place["percent"].get<double>();
    return std::isnan(n) ? 0 : std::clamp(n, 0.0, 100.0);
}

bool is_edited(const Json& card, const std::string& field) { return card["edits"].contains(field); }

std::vector<Location> locations_of(const Json& card) {
    std::vector<Location> out;
    for (const Json& f : card["files"]) {
        for (const Json& l : f["locations"]) out.push_back(location_of(l));
    }
    return out;
}

bool rename_tag(Json& card, const std::string& tag, const std::string& name) {
    const auto old = card_list(card, "tags");
    std::vector<std::string> tags;
    for (const std::string& t : old) {
        const std::string& now = t == tag ? name : t;
        if (!now.empty() && std::find(tags.begin(), tags.end(), now) == tags.end()) tags.push_back(now);
    }
    if (tags == old) return false;
    card["tags"] = tags;
    return true;
}

bool add_tag(Json& card, const std::string& tag) {
    auto tags = card_list(card, "tags");
    if (std::find(tags.begin(), tags.end(), tag) != tags.end()) return false;
    tags.push_back(tag);
    card["tags"] = tags;
    return true;
}

// ---------------------------------------------------------------- opening
Library::Library(Disk& disk, Path root, const Progress& progress) : disk_(disk), cards_(disk, std::move(root)) {
    open(progress);
}

void Library::open(const Progress& progress) {
    for (int attempt = 0;; ++attempt) {
        try {
            open_index();
            sync(progress);
            load();
            return;
        } catch (const SqliteError& e) {            // a damaged index: it is made again from the cards
            if (attempt > 0) throw LibraryError(std::string("the index cannot be made: ") + e.what());
            drop_index();
        }
    }
}

Library::~Library() {
    try {
        if (index_) index_->commit();
    } catch (const SqliteError&) {      // the next start reads the changed cards again
    }
}

void Library::open_index() {
    for (int attempt = 0; attempt < 2; ++attempt) {
        index_.emplace(cards_.root() / "index.sqlite");
        int version = 0;
        std::int64_t tables = 0;
        {
            Query q = index_->query("PRAGMA user_version");
            if (q.next()) version = static_cast<int>(q.number(0));
        }
        {
            Query q = index_->query("SELECT count(*) FROM sqlite_master");
            if (q.next()) tables = q.number(0);
        }
        if (version == index_version && tables > 0) {
            Query q = index_->query("PRAGMA quick_check(1)");
            if (q.next() && q.text(0) == "ok") return;
        } else if (tables == 0) {
            index_->execute("BEGIN;" + std::string(schema) + "PRAGMA user_version = " + std::to_string(index_version) + ";COMMIT;");
            return;
        }
        drop_index();
    }
}

void Library::drop_index() {
    index_.reset();
    for (const char* end : {"", "-wal", "-shm", "-journal"}) {
        disk_.remove(cards_.root() / (std::string("index.sqlite") + end));
    }
}

void Library::sync(const Progress& progress) {
    broken_.clear();
    std::unordered_map<std::string, FileStamp> known;
    {
        Query q = index_->query("SELECT id, card_time, card_size FROM books");
        while (q.next()) known[q.text(0)] = {q.number(2), q.number(1), true};
    }
    std::vector<std::string> todo;
    for (const std::string& id : cards_.ids()) {
        const auto i = known.find(id);
        FileStamp now;
        try {
            now = file_stamp(cards_.card_file(id));
        } catch (const DiskError&) {        // it cannot be read, and get() tells the same
        }
        if (i == known.end() || i->second.size != now.size || i->second.time != now.time) todo.push_back(id);
        if (i != known.end()) known.erase(i);
    }
    index_->begin();
    for (const auto& gone : known) unindex(gone.first);
    for (std::size_t n = 0; n < todo.size(); ++n) {
        if (progress && n % 100 == 0) progress(n, todo.size());
        const auto card = cards_.get(todo[n]);
        if (card) {
            put_index(card->data);
        } else {
            unindex(todo[n]);
            broken_.push_back(todo[n] + ".json");
        }
        tick();
    }
    commit();
}

void Library::load() {
    rows_.clear();
    Query q = index_->query(select_rows);
    while (q.next()) {
        Row r;
        int c = 0;
        const auto text = [&](std::string& to) { to = q.text(c++); };
        const auto number = [&](int& to) { to = static_cast<int>(q.number(c++)); };
        for (std::string* s : {&r.id, &r.title, &r.authors, &r.sort, &r.series, &r.number, &r.year, &r.format}) text(*s);
        r.percent = q.real(c++);
        text(r.status);
        number(r.rating);
        text(r.added);
        text(r.opened);
        r.missing = q.number(c++) != 0;
        r.drm = q.number(c++) != 0;
        for (std::string* s : {&r.search, &r.tags, &r.genres, &r.lang, &r.publisher, &r.isbn, &r.note, &r.files}) text(*s);
        number(r.notes);
        text(r.comments);
        number(r.ai);
        number(r.fame);
        for (std::string* s : {&r.age, &r.author_key, &r.series_key, &r.title_key}) text(*s);
        r.number_key = q.real(c++);
        std::string id = r.id;
        rows_.insert_or_assign(rows_.end(), std::move(id), std::move(r));
    }
}

// ---------------------------------------------------------------- saved searches
std::vector<Library::Virtual> Library::virtual_libraries() const {
    std::vector<Virtual> out;
    const auto found = cards_.library().find("virtual");
    if (found == cards_.library().end() || !found->is_array()) return out;
    for (const Json& v : *found) {
        const std::string name = v.is_object() ? text_of(v, "name") : "";
        if (!name.empty() && v.contains("query") && v["query"].is_string()) out.push_back({name, v["query"]});
    }
    return out;
}

void Library::set_virtual(const Virtual& fresh, const std::string& old) {
    Json out = Json::array();
    bool placed = false;
    const auto place = [&] {
        if (!placed) out.push_back({{"name", fresh.name}, {"query", fresh.query}});
        placed = true;
    };
    for (const Virtual& v : virtual_libraries()) {
        if (v.name == fresh.name || (!old.empty() && v.name == old)) {
            place();
        } else {
            out.push_back({{"name", v.name}, {"query", v.query}});
        }
    }
    place();
    Json data = cards_.library();
    data["virtual"] = std::move(out);
    cards_.save_library(data);
}

void Library::drop_virtual(const std::string& name) {
    Json out = Json::array();
    for (const Virtual& v : virtual_libraries()) {
        if (v.name != name) out.push_back({{"name", v.name}, {"query", v.query}});
    }
    Json data = cards_.library();
    data["virtual"] = std::move(out);
    cards_.save_library(data);
}

// ---------------------------------------------------------------- the index
void Library::commit() {
    index_->commit();
    committed_ = std::chrono::steady_clock::now();
}

void Library::tick() {
    if (std::chrono::steady_clock::now() - committed_ >= commit_every) commit();
}

void Library::unindex(const std::string& id) {
    index_->begin();
    (index_->query("DELETE FROM books WHERE id = ?") << id).run();
    (index_->query("DELETE FROM files WHERE book = ?") << id).run();
    (index_->query("DELETE FROM locations WHERE book = ?") << id).run();
}

void Library::put_index(const Json& card, std::optional<bool> missing) {
    Row r = row_of(card);
    const FileStamp stamp = file_stamp(cards_.card_file(r.id));
    unindex(r.id);
    if (!missing) {
        missing = true;
        for (const Json& f : card["files"]) {
            for (const Json& l : f["locations"]) {
                if (*missing && file_exists(path_of(l["path"].get_ref<const std::string&>()))) missing = false;
            }
        }
    }
    r.missing = *missing;
    {
        static const std::string sql = [] {
            std::string s = "INSERT INTO books VALUES (?";
            for (int i = 1; i < 34; ++i) s += ", ?";
            return s + ")";
        }();
        Query q = index_->query(sql);
        q << r.id << r.title << r.authors << r.sort << r.series << r.number << r.year << r.format << r.percent << r.status
          << r.rating << r.added << r.opened << int{r.missing} << int{r.drm} << r.search << r.tags << r.genres << r.lang
          << r.publisher << r.isbn << r.note << r.files << r.notes << r.comments << r.ai << r.fame << r.age << r.author_key
          << r.series_key << r.title_key << r.number_key << stamp.time << stamp.size;
        q.run();
    }
    for (const Json& f : card["files"]) {
        const std::string& sha = f["sha256"].get_ref<const std::string&>();
        (index_->query("INSERT OR REPLACE INTO files VALUES (?, ?, ?)") << sha << r.id << f["size"].get<std::int64_t>()).run();
        for (const Json& x : f["locations"]) {
            const Location l = location_of(x);
            (index_->query("INSERT INTO locations VALUES (?, ?, ?, ?, ?, ?)")
             << l.path << l.member << l.size << l.time << sha << r.id)
                .run();
        }
    }
    std::string id = r.id;
    rows_.insert_or_assign(std::move(id), std::move(r));
}

void Library::save(Card& card, bool hurry, std::optional<bool> missing) {
    cards_.save(card, !hurry || is_precious(card.data));
    put_index(card.data, missing);
}

std::string Library::find_sha(const std::string& sha) {
    Query q = index_->query("SELECT book FROM files WHERE sha = ?");
    q << sha;
    return q.next() ? q.text(0) : std::string();
}

void Library::set_missing(const std::vector<std::string>& ids) {
    index_->begin();
    index_->execute("UPDATE books SET missing = 0 WHERE missing != 0");
    for (auto& row : rows_) row.second.missing = false;
    for (const std::string& id : ids) {
        (index_->query("UPDATE books SET missing = 1 WHERE id = ?") << id).run();
        if (const auto i = rows_.find(id); i != rows_.end()) i->second.missing = true;
    }
}

std::vector<const Row*> Library::find(std::string_view query, Order order, bool reverse) const {
    const RowTest test = compile_query(query);
    std::vector<const Row*> out;
    for (const auto& row : rows_) {
        if (!test || test(row.second)) out.push_back(&row.second);
    }
    sort_rows(out, order, reverse);
    return out;
}

// ---------------------------------------------------------------- folders
std::vector<Folder> Library::folders() const {
    std::vector<Folder> out;
    const Json& library = cards_.library();
    const auto found = library.find("folders");
    if (found == library.end() || !found->is_array()) return out;
    for (const Json& f : *found) {
        if (!f.is_object() || !f.contains("path") || !f["path"].is_string()) continue;
        const auto texts = f.find("texts");
        out.push_back({f["path"], texts == f.end() || !texts->is_boolean() || texts->get<bool>()});
    }
    return out;
}

void Library::set_folder(const Folder& folder) {
    const std::string path = utf8_of(full_path(path_of(folder.path)));
    Json library = cards_.library();
    Json& all = library["folders"];
    if (!all.is_array()) all = Json::array();
    const auto same = std::find_if(all.begin(), all.end(), [&](const Json& f) { return f.is_object() && f.value("path", Json()) == path; });
    if (same != all.end()) {
        (*same)["texts"] = folder.texts;
    } else {
        all.push_back({{"path", path}, {"texts", folder.texts}});
    }
    cards_.save_library(library);
}

void Library::drop_folder(const std::string& path) {
    Json library = cards_.library();
    Json left = Json::array();
    for (const Json& f : library["folders"]) {
        if (!f.is_object() || f.value("path", Json()) != path) left.push_back(f);
    }
    library["folders"] = std::move(left);
    cards_.save_library(library);
}

// ---------------------------------------------------------------- the book folder
void Library::set_option(const char* name, Json value) {
    Json library = cards_.library();
    library[name] = std::move(value);
    cards_.save_library(library);
}

std::string Library::book_folder() const {
    const auto i = cards_.library().find("book_folder");
    return i != cards_.library().end() && i->is_string() ? i->get<std::string>() : "";
}

std::optional<bool> Library::copy_books() const {
    const auto i = cards_.library().find("copy_books");
    return i != cards_.library().end() && i->is_boolean() ? std::optional(i->get<bool>()) : std::nullopt;
}

bool Library::keep_originals() const {
    const auto i = cards_.library().find("keep_originals");
    return i != cards_.library().end() && i->is_boolean() && i->get<bool>();
}

bool Library::is_own(const std::string& path) const {
    const std::string folder = book_folder();
    if (folder.empty()) return false;
    const auto inside = [](const Path& file, const Path& root) {
#ifdef _WIN32
        const std::string name = to_utf8(lower(from_utf8(utf8_of(file)))), begin = to_utf8(lower(from_utf8(utf8_of(root))));
        const char separator = '\\';
#else
        const std::string& name = file.native();
        const std::string& begin = root.native();
        const char separator = '/';
#endif
        return name.starts_with(begin) && name.size() > begin.size() && (begin.ends_with(separator) || name[begin.size()] == separator);
    };
    const Path file = full_path(path_of(path)), root = full_path(path_of(folder));
    if (inside(file, root)) return true;
    std::error_code e, f;                   // the same folder may be reached by a link
    const Path real_file = std::filesystem::weakly_canonical(file, e), real_root = std::filesystem::weakly_canonical(root, f);
    return !e && !f && inside(real_file, real_root);
}

bool Library::is_disconnected() {
    const std::string folder = book_folder();
    std::error_code e;
    if (folder.empty()) return false;
    if (!std::filesystem::is_empty(path_of(folder), e) && !e) return false;
    Query q = index_->query("SELECT DISTINCT path FROM locations");
    while (q.next()) {
        if (is_own(q.text(0))) return true;
    }
    return false;
}

std::int64_t Library::total_size(const std::vector<std::string>& ids) {
    std::int64_t out = 0;
    for (const std::string& id : ids) {
        Query q = index_->query("SELECT sum(size) FROM files WHERE book = ?");
        q << id;
        if (q.next()) out += q.number(0);
    }
    return out;
}

std::vector<std::string> Library::in_order_of_files(std::vector<std::string> ids) {
    std::unordered_map<std::string, std::size_t> order;
    Query q = index_->query("SELECT book FROM locations ORDER BY path, rowid");
    while (q.next()) order.try_emplace(q.text(0), order.size());
    const auto place = [&](const std::string& id) {
        const auto found = order.find(id);
        return found != order.end() ? found->second : order.size();
    };
    std::stable_sort(ids.begin(), ids.end(), [&](const std::string& a, const std::string& b) { return place(a) < place(b); });
    return ids;
}

// ---------------------------------------------------------------- books
std::optional<Json> Library::get(const std::string& id) const {
    auto card = cards_.get(id);
    return card ? std::optional(std::move(card->data)) : std::nullopt;
}

std::string Library::removed_id(const std::string& sha) {
    if (!removed_) {
        removed_.emplace();
        for (const std::string& id : cards_.removed_ids()) {
            if (const auto card = cards_.get_removed(id)) {
                for (const Json& f : card->data["files"]) (*removed_)[f["sha256"]] = id;
            }
        }
    }
    const auto found = removed_->find(sha);
    return found != removed_->end() ? found->second : "";
}

// The first version of a book may live on under this name.
std::string Library::free_id(const std::string& base) const {
    std::string id = base;
    for (int n = 2; !cards_.is_free(id); ++n) id = base + "-" + std::to_string(n);
    return id;
}

Library::AddResult Library::add(const BookInfo& info, const std::string& sha, std::int64_t size, const Location& location,
                                bool hurry, const std::function<void(Json&, bool)>& change) {
    if (const std::string id = find_sha(sha); !id.empty()) {
        if (auto card = cards_.get(id)) {
            add_location(card->data, sha, location);
            if (change) change(card->data, false);
            save(*card, hurry);
            if (!hurry) commit();
            return {id, Added::known};
        }
    }
    const std::string old_id = removed_id(sha);
    std::optional<Card> card = old_id.empty() ? std::nullopt : cards_.get_removed(old_id);
    const Added how = card ? Added::restored : Added::fresh;
    if (card) {
        card->mended = card->recovered = false;     // its file does not lie among the others
        add_location(card->data, sha, location);
    } else {
        card = Card{new_card(info, sha, size, location)};
    }
    const std::string id = free_id(card->data["id"]);
    card->data["id"] = id;
    if (change) change(card->data, how == Added::fresh);
    save(*card, hurry && how == Added::fresh);
    if (how == Added::restored) {                   // not before the card is safe at its new place
        cards_.forget_removed(old_id);
        removed_.reset();
    }
    if (!hurry) commit();
    return {id, how};
}

Json Library::update(const std::string& id, const std::function<bool(Json&)>& change, bool hurry) {
    auto card = cards_.get(id);
    if (!card) throw LibraryError("the card cannot be read");
    if (change(card->data)) {
        save(*card, hurry);
        if (!hurry) commit();
    }
    return std::move(card->data);
}

void Library::replace_contents(const std::string& id, const std::string& old_sha, const BookInfo& info, const std::string& sha,
                               std::int64_t size, const Location& location, const std::function<void(Json&, bool)>& change) {
    update(id, [&](Json& card) {
        for (Json& f : card["files"]) {
            if (f["sha256"] != old_sha) continue;
            if (!f.contains("previous") || !f["previous"].is_array()) f["previous"] = Json::array();
            f["previous"].push_back(old_sha);
            for (const Json& x : f["locations"]) {      // copy_books() deletes them when the new version is copied
                const std::string path = x["path"];
                if (path == location.path || !is_own(path)) continue;
                if (!f.contains("old_copies") || !f["old_copies"].is_array()) f["old_copies"] = Json::array();
                f["old_copies"].push_back(path);
            }
            f["sha256"] = sha;
            f["size"] = size;
            f["type"] = info.format;
            f["drm"] = info.drm;
            f["locations"] = Json::array({to_json(location)});
        }
        card["meta"] = meta_of(info);
        if (change) change(card, false);
        return true;
    });
}

void Library::refresh(const std::string& id, const BookInfo& info, bool hurry) {
    update(
        id,
        [&](Json& card) {
            card["meta"] = meta_of(info);
            for (const std::string& t : info.tags) add_tag(card, t);
            if (card["rating"] == 0) card["rating"] = info.rating;
            return true;
        },
        hurry);
}

void Library::remove(const std::string& id) {
    cards_.remove(id);
    removed_.reset();
    unindex(id);
    rows_.erase(id);
    commit();
}

bool Library::restore(const std::string& id) {
    const auto card = cards_.get_removed(id);
    if (!card || !cards_.is_free(id)) return false;
    for (const Json& f : card->data["files"]) {
        if (!find_sha(f["sha256"]).empty()) return false;
    }
    cards_.restore(id);
    removed_.reset();
    put_index(card->data);
    index_->execute("DELETE FROM rejected");        // its file may have been moved meanwhile
    commit();
    return true;
}

// ---------------------------------------------------------------- cards from another library
void join_notes(Json& mine, const Json& theirs) {
    for (const Json& note : theirs) {
        const auto same = std::find_if(mine.begin(), mine.end(), [&](const Json& n) { return n.value("id", Json()) == note.value("id", Json()); });
        if (same == mine.end()) {
            mine.push_back(note);
        } else if (text_of(note, "changed") > text_of(*same, "changed")) {
            *same = note;
        }
    }
}

namespace {

std::string join_texts(const std::string& mine, const std::string& theirs) {
    const std::string a = to_utf8(strip(from_utf8(mine))), b = to_utf8(strip(from_utf8(theirs)));
    if (b.empty() || a.find(b) != a.npos) return mine;
    return a.empty() || b.find(a) != b.npos ? theirs : a + "\n\n" + b;
}

// is_free: does no other book of the library have this file?
void join_cards(Json& mine, const Json& theirs, const std::function<bool(const std::string&)>& is_free) {
    for (const auto& [field, value] : theirs["edits"].items()) {
        if (!mine["edits"].contains(field) && mine["meta"].value(field, Json()) != value) mine["edits"][field] = value;
    }
    for (const Json& t : theirs["tags"]) add_tag(mine, t);
    if (mine["rating"] == 0) mine["rating"] = theirs["rating"];
    if (mine["status"] == "new") mine["status"] = theirs["status"];
    mine["note"] = join_texts(mine["note"], theirs["note"]);
    const std::string opened = theirs["opened"], added = theirs["added"];
    const bool later = opened > mine["opened"].get<std::string>();
    if (!theirs["position"].is_null() && (later || mine["position"].is_null())) mine["position"] = theirs["position"];
    if (later) mine["opened"] = opened;
    if (!added.empty() && (mine["added"] == "" || added < mine["added"].get<std::string>())) mine["added"] = added;
    for (const char* kind : {"bookmarks", "highlights"}) join_notes(mine[kind], theirs[kind]);
    for (const Json& file : theirs["files"]) {
        const auto same = std::find_if(mine["files"].begin(), mine["files"].end(), [&](const Json& f) { return f["sha256"] == file["sha256"]; });
        if (same == mine["files"].end()) {
            if (is_free(file["sha256"])) mine["files"].push_back(file);
            continue;
        }
        Json& places = (*same)["locations"];
        for (const Json& place : file["locations"]) {
            const Location l = location_of(place);
            if (std::none_of(places.begin(), places.end(), [&](const Json& x) { return location_of(x).same_place(l); })) places.push_back(place);
        }
    }
    for (const auto& [key, value] : theirs.items()) {           // of a newer or another program
        if (!mine.contains(key) || mine[key].is_null()) mine[key] = value;
    }
}

}  // namespace

Library::Taken Library::take(Json card, bool hurry) {
    std::string id;
    for (const Json& f : card["files"]) {
        if (id.empty()) id = find_sha(f["sha256"]);
    }
    if (!id.empty()) {
        bool changed = false;
        update(
            id,
            [&](Json& mine) {
                const Json before = mine;
                join_cards(mine, card, [&](const std::string& sha) { return find_sha(sha).empty(); });
                return changed = mine != before;
            },
            hurry);
        return changed ? Taken::changed : Taken::same;
    }
    for (const Json& f : card["files"]) {
        if (!removed_id(f["sha256"]).empty()) return Taken::removed;
    }
    Card fresh{std::move(card)};
    fresh.data["id"] = free_id(fresh.data["id"]);
    save(fresh, hurry);
    if (!hurry) commit();
    return Taken::fresh;
}

bool Library::take_removed(Json card) {
    for (const Json& f : card["files"]) {
        if (!find_sha(f["sha256"]).empty() || !removed_id(f["sha256"]).empty()) return false;
    }
    cards_.add_removed(std::move(card));
    removed_.reset();
    return true;
}

void Library::finish_restore(const Progress& progress) {
    rows_.clear();
    removed_.reset();
    try {
        drop_index();
        cards_.finish_restore();
    } catch (const DiskError&) {            // the program goes on with the library that is there, and so does the next start
        try {
            disk_.remove(cards_.restoring_dir() / "ready");
        } catch (const DiskError&) {        // the first error is the one to tell
        }
        open(progress);
        throw;
    }
    open(progress);
}

}  // namespace dorli
