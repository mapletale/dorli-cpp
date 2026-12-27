// The whole program with a small library, for tests of the windows.
#pragma once

#include <algorithm>
#include <catch2/catch_message.hpp>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fake_console.h"
#include "fake_net.h"
#include "temporary.h"

using namespace dorli;

inline void put(const Path& file, const std::string& text) {
    Disk disk;
    write_atomic(disk, file, text);
}

inline std::string fb2(const std::string& title, const std::string& author = "Ким") {
    return "<FictionBook><description><title-info><genre>sf</genre><author><first-name>Анна</first-name><last-name>" + author +
           "</last-name></author><book-title>" + title + "</book-title><annotation><p>О книге " + title +
           "</p></annotation><date>1961</date><lang>ru</lang></title-info></description><body><section><p>Текст " + title +
           "</p></section></body></FictionBook>";
}

// A library with a few books on the disk, and the program with a terminal of its own.
struct Program {
    Temporary t;
    Disk disk;
    FakeConsole console;
    FakeDesktop desktop;
    Path books = t.path / path_of("книги"), data = t.path / "data", settings = t.path / "settings.json";
    std::unique_ptr<const Net> site;        // the internet for the next run
    std::string last;           // the picture at the end
    std::vector<std::string> pictures;

    Program() {
        put(data / "library.json", R"({"format": 1, "folders": [], "copy_books": false})");      // no question about it
        put(books / "a.fb2", fb2("Альфа"));
        put(books / "b.fb2", fb2("Бета", "Лем"));
        put(books / "v.fb2", fb2("Вега", "Лем"));
    }
    // Runs until the keys end; the terminal is then closed.
    void run(const std::string& keys, Disk* other = nullptr, const std::vector<std::string>& paths = {}) {
        Library library(other ? *other : disk, data);
        App app(console, desktop, other ? *other : disk, library, settings, 256);
        app.ui.top_folder = t.path;
        app.net = site ? std::move(site) : std::make_unique<FakeNet>();
        console.press(keys);
        pictures.clear();
        console.look = [&](std::size_t) { pictures.push_back(last = picture(app.ui.screen)); };
        app.run(paths);
        console.look = {};
    }
    void scan() { run("Enter", nullptr, {utf8_of(books)}); }
    std::map<std::string, Json> cards() {
        std::map<std::string, Json> out;
        Library library(disk, data);
        for (const auto& row : library.rows()) out[(*library.get(row.first))["meta"]["title"]] = *library.get(row.first);
        return out;
    }
    // A test that fails prints the picture.
    bool shows(const std::string& text) const {
        const bool found = last.find(text) != std::string::npos;
        if (!found) UNSCOPED_INFO(last);
        return found;
    }
    bool showed(const std::string& text) const {
        return std::any_of(pictures.begin(), pictures.end(), [&](const std::string& p) { return p.find(text) != p.npos; });
    }
};
