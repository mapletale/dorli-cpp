// Works with a library by commands in JSON, one a line, and answers each with a line. The comparison with Dornix
// Library uses it, see tests/compare/library.py.
//
//     library_dump DATA
#include <iostream>

#include "backup.h"
#include "bookfolder.h"
#include "dlbook.h"
#include "library.h"
#include "scan.h"

namespace {

using namespace dorli;

Json scan(Library& library, const Json& command) {
    Scanner scanner(library);
    if (command.contains("file")) {
        scanner.add_file(path_of(command["file"].get<std::string>()));
    } else {
        scanner.run();
    }
    Json out;
    out["problems"] = Json::array();
    for (const auto& p : scanner.problems) out["problems"].push_back({p.path, p.reason});
    out["changed"] = Json::array();
    for (const auto& c : scanner.changed) {
        out["changed"].push_back({c.id, c.title, c.sha});
        if (command.contains("keep")) scanner.resolve(c, command["keep"].get<bool>());
    }
    out["added"] = scanner.added;
    out["known"] = scanner.known;
    out["restored"] = scanner.restored;
    out["missing"] = scanner.missing;
    return out;
}

Json rows(const Library& library) {
    Json out = Json::array();
    for (const auto& [id, r] : library.rows()) {
        out.push_back({r.id, r.title, r.authors, r.sort, r.series, r.number, r.year, r.format, r.percent, r.status, r.rating,
                       r.opened, r.missing, r.drm, r.search, r.tags, r.genres, r.lang, r.publisher, r.isbn, r.note, r.files,
                       r.notes, r.comments, r.ai, r.fame, r.age});
    }
    return out;
}

Json answer(Library& library, const Json& command) {
    const std::string what = command["do"];
    if (what == "folder") library.set_folder({command["path"], command.value("texts", true)});
    if (what == "scan") return scan(library, command);
    if (what == "rows") return rows(library);
    if (what == "remove") library.remove(command["id"]);
    if (what == "restore") return library.restore(command["id"]);
    if (what == "update") {
        return library.update(command["id"], [&](Json& card) {
            for (const auto& [key, value] : command["set"].items()) set_card_value(card, key, value);
            return true;
        });
    }
    if (what == "pack") {
        std::optional<Picture> cover;
        if (command["cover"].is_string()) cover = {command["cover"], "x"};
        const std::string book = read_file(path_of(command["source"].get<std::string>()));
        Disk().write(path_of(command["path"].get<std::string>()),
                     make_dlbook(command["card"], command["name"].get<std::string>(), book, cover, command["personal"]), false);
    }
    if (what == "copy") {
        library.set_book_folder(command["path"]);
        const auto copied = copy_books(library, without_copy(library));
        const Originals found(library, copied.copied);
        return {{"copied", copied.copied}, {"failed", copied.failed.size()}, {"paths", found.paths}, {"kept", found.kept}, {"size", found.size}};
    }
    if (what == "delete") {
        Originals found(library, command["ids"].get<std::vector<std::string>>());
        found.remove();
        return {found.deleted, found.failed};
    }
    if (what == "backup") return back_up(library, path_of(command["path"].get<std::string>()), {}, command.value("files", false))->books;
    if (what == "import" || what == "replace") {
        OtherLibrary other(path_of(command["path"].get<std::string>()), library);
        const Path books = path_of(command.value("books", ""));
        if (what == "replace") return restore_cards(library, other, {}, books)->files;
        const ImportResult r = import_cards(library, other, {}, books);
        return {r.fresh, r.changed, r.same, r.removed, r.unread.size()};
    }
    if (what == "find") {
        Json out = Json::array();
        const auto order = order_named(command.value("order", "author"));
        for (const Row* r : library.find(command["query"].get<std::string>(), order.value(), command.value("reverse", false))) {
            out.push_back(r->id);
        }
        return out;
    }
    if (what == "categories") {
        std::vector<const Row*> all;
        for (const auto& row : library.rows()) all.push_back(&row.second);
        Json out = Json::object();
        for (const auto& c : categories(all)) {
            Json& values = out[c.field] = Json::array();
            for (const auto& v : c.values) values.push_back({v.value, v.books, v.query});
        }
        return out;
    }
    return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    Disk disk;
    Library library(disk, path_of(argv[1]));
    for (std::string line; std::getline(std::cin, line);) {
        Json out;
        try {
            out = answer(library, *parse_json(line));
        } catch (const std::exception& e) {
            out = {{"error", e.what()}};
        }
        std::cout << out.dump(-1, ' ', true) << std::endl;
    }
}
