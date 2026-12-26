#include "dlbook.h"

#include <algorithm>
#include <array>

#include "assessment.h"
#include "books.h"
#include "library.h"
#include "notes.h"
#include "sha256.h"

namespace dorli {

namespace {

constexpr int dlbook_version = 1;
constexpr const char *head_name = "dlbook.json", *card_name = "card.json";
constexpr std::size_t max_json = std::size_t{64} << 20, max_notes = 100000;
constexpr std::array<const char*, 8> text_fields = {"title", "series", "number", "year", "lang", "publisher", "isbn", "annotation"};
constexpr std::array<const char*, 2> list_fields = {"authors", "genres"};

const Json& value_of(const Json& data, const char* key) {
    static const Json nothing;
    const auto i = data.is_object() ? data.find(key) : data.end();
    return data.is_object() && i != data.end() ? *i : nothing;
}

Json string_or_empty(const Json& v) { return v.is_string() ? v : Json(""); }

// Of several members with one name the last one counts, as everywhere.
Zip::Item item_of(const Zip& zip, const std::string& member) {
    std::optional<Zip::Item> found;
    for (Zip::Item& i : zip.items()) {
        if (i.member == member) found = std::move(i);
    }
    if (!found) throw BookError("damaged file: " + member);
    return *found;
}

Json read_object(Zip& zip, const char* member) {
    try {
        auto data = parse_json(zip.read_item(item_of(zip, member), max_json));
        if (data && data->is_object()) return std::move(*data);
    } catch (const ZipTooLarge&) {
        throw BookError("the file is too large");
    } catch (const ZipError&) {
    }
    throw BookError(std::string("damaged file: ") + member);
}

Json strings(const Json& v) {
    Json out = Json::array();
    for (std::size_t i = 0; v.is_array() && i < v.size(); ++i) {
        if (v[i].is_string() && !strip(from_utf8(v[i].get_ref<const std::string&>())).empty()) out.push_back(v[i]);
    }
    return out;
}

Json facts(const Json& from) {
    Json out = Json::object();
    for (const char* f : text_fields) {
        if (const Json& v = value_of(from, f); v.is_string()) out[f] = v;
    }
    for (const char* f : list_fields) {
        if (const Json& v = value_of(from, f); v.is_array()) out[f] = strings(v);
    }
    return out;
}

// Nothing if it is not an anchor.
Json clean_anchor(const Json& from) {
    Json out = Json::object();
    for (const char* key : {"chapter", "block", "start", "end", "parser"}) {
        const Json& v = value_of(from, key);
        if (v.is_number_integer()) out[key] = v;
        else if (from.is_object() && from.contains(key)) return nullptr;
    }
    for (const char* key : {"exact", "prefix", "suffix"}) {
        const Json& v = value_of(from, key);
        if (v.is_string()) out[key] = v;
        else if (from.is_object() && from.contains(key)) return nullptr;
    }
    return out.contains("chapter") && out.contains("block") && out.contains("start") ? out : Json(nullptr);
}

Json clean_notes(const Json& from, bool bookmarks) {
    Json out = Json::array();
    for (std::size_t i = 0; from.is_array() && i < from.size() && i < max_notes; ++i) {
        const Json& n = from[i];
        if (const Json& id = value_of(n, "id"); !id.is_string() || id == "") continue;
        Json note = Json::object();
        for (const char* key : {"id", "created", "changed", "chapter"}) note[key] = string_or_empty(value_of(n, key));
        const Json& percent = value_of(n, "percent");
        note["percent"] = percent.is_number() ? percent : Json(0);
        if (bookmarks) {
            Json place = clean_anchor(value_of(n, "place"));
            if (place.is_null()) continue;
            note["name"] = string_or_empty(value_of(n, "name"));
            note["place"] = std::move(place);
        } else {
            Json parts = Json::array();
            const Json& given = value_of(n, "parts");
            for (std::size_t p = 0; given.is_array() && p < given.size(); ++p) parts.push_back(clean_anchor(given[p]));
            if (parts.empty() || std::any_of(parts.begin(), parts.end(), [](const Json& a) { return a.is_null(); })) continue;
            const Json color = string_or_empty(value_of(n, "color"));
            note["color"] = color_index(color) >= 0 ? color : Json("");
            note["comment"] = string_or_empty(value_of(n, "comment"));
            note["parts"] = std::move(parts);
        }
        out.push_back(std::move(note));
    }
    return out;
}

std::string stripped(const Json& text) { return to_utf8(strip(from_utf8(text.get<std::string>()))); }

// A name that every system takes.
std::string plain_name(std::string_view name) {
    Text out = from_utf8(printable(name.substr(name.find_last_of("/\\") + 1)));
    for (char32_t& c : out) {
        if (c < 0x20 || TextView(U"\\/:*?\"<>|").find(c) != TextView::npos) c = U'_';
    }
    return to_utf8(out);
}

}  // namespace

bool is_dlbook(std::string_view name) { return to_utf8(lower(from_utf8(name))).ends_with(".dlbook"); }

std::string make_dlbook(const Json& card, std::string_view name, std::string_view data, const std::optional<Picture>& cover, bool personal) {
    Json mine = card;
    for (const char* key : {"files", "added", "opened"}) mine.erase(key);
    if (!personal) {
        for (const char* key : {"position", "status", "rating"}) mine.erase(key);
    }
    const std::string member = "book/" + plain_name(name);
    std::vector<ZipFile> files = {{head_name, dump_json({{"dlbook", dlbook_version},
                                                        {"program", std::string("dorli-cpp ") + DORLI_VERSION},
                                                        {"book", member},
                                                        {"sha256", sha256(data)}})},
                                  {card_name, dump_json(mine)},
                                  {member, std::string(data)}};
    if (cover) files.push_back({"cover." + cover->extension, cover->data});
    return make_zip(files);
}

Zip::Item dlbook_book(Zip& zip) {
    const Json head = read_object(zip, head_name);
    const Json &version = value_of(head, "dlbook"), &book = value_of(head, "book");
    if (!version.is_number_integer() || version.get<std::int64_t>() > dlbook_version) {
        throw BookError("the file was made by a newer version of the program");
    }
    if (!book.is_string()) throw BookError(std::string("damaged file: ") + head_name);
    return item_of(zip, book.get<std::string>());
}

Json dlbook_card(Zip& zip) {
    const Json raw = read_object(zip, card_name);
    const Json &rating = value_of(raw, "rating"), &status = value_of(raw, "status"), &percent = value_of(value_of(raw, "position"), "percent");
    Json out = {{"meta", facts(value_of(raw, "meta"))},
                {"edits", facts(value_of(raw, "edits"))},
                {"tags", strings(value_of(raw, "tags"))},
                {"note", string_or_empty(value_of(raw, "note"))},
                {"rating", rating.is_number_integer() && rating >= 1 && rating <= 5 ? rating : Json(0)},
                {"status", status == "reading" || status == "finished" || status == "paused" ? status : Json("new")},
                {"position", clean_anchor(value_of(raw, "position"))},
                {"bookmarks", clean_notes(value_of(raw, "bookmarks"), true)},
                {"highlights", clean_notes(value_of(raw, "highlights"), false)},
                {"assessment", checked_assessment(value_of(raw, "assessment"))}};
    if (!percent.is_number()) {
        out["position"] = nullptr;
    } else if (!out["position"].is_null()) {
        out["position"]["percent"] = percent;
    }
    out["meta"]["sort"] = strings(value_of(value_of(raw, "meta"), "sort"));
    return out;
}

void join_dlbook(Json& card, const Json& theirs, bool fresh) {
    if (fresh) {
        const Json authors = value_of(card["meta"], "authors");
        for (const auto& [field, value] : theirs["meta"].items()) {
            if (field != "sort") card["meta"][field] = value;
        }
        if (const Json& now = value_of(card["meta"], "authors"); now != authors) {      // the list is sorted by these names
            Json sort = theirs["meta"]["sort"];
            if (sort.size() != now.size()) {
                sort = Json::array();
                for (const Json& a : now) sort.push_back(surname_first(a.get<std::string>()));
            }
            card["meta"]["sort"] = std::move(sort);
        }
        for (const auto& [field, value] : theirs["edits"].items()) card["edits"][field] = value;
        card["status"] = theirs["status"];
    } else {
        for (const auto& [field, value] : theirs["edits"].items()) {
            const Json mine = card_value(card, field);
            if (value != "" && !value.empty() && (mine == "" || mine.empty())) card["edits"][field] = value;
        }
    }
    for (const Json& t : theirs["tags"]) add_tag(card, t);
    if (card["rating"] == 0) card["rating"] = theirs["rating"];
    if (card["position"].is_null()) card["position"] = theirs["position"];
    if (!theirs["assessment"].empty() && value_of(card, "assessment").empty()) card["assessment"] = theirs["assessment"];
    const std::string mine = stripped(card["note"]), note = stripped(theirs["note"]);
    if (!note.empty() && mine.find(note) == mine.npos) card["note"] = mine.empty() ? note : mine + "\n\n" + note;
    for (const char* kind : {"bookmarks", "highlights"}) join_notes(card[kind], theirs[kind]);
}

}  // namespace dorli
