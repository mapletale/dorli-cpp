// The panels of the main window: virtual libraries and tags on the left, the selected book on the right.
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "layout.h"
#include "search.h"
#include "ui.h"

namespace dorli {

class App;

// A tree of two levels. Choosing a line changes the filter of the list.
class Browser {
public:
    explicit Browser(App& app) : app_(app) {}
    // The books of the open library have changed. They are counted when the panel is on the screen.
    void load(const std::vector<const Row*>& books);
    void draw(int y, int h, int w, bool active);
    bool handle(const Event& e);        // false if the key means nothing here
    void click(int y);

private:
    struct Entry {
        std::string group;
        bool heading = false;
        std::string text;
        std::optional<int> count;
        std::string query;              // for a virtual library its name
    };
    void count();
    void build();
    void choose(bool add);
    void toggle(const std::string& group);

    App& app_;
    std::set<std::string> open_ = {"virtual", "tags", "genres"};
    bool counted_ = false;
    std::vector<const Row*> books_;
    std::vector<Categories> data_;
    std::map<std::string, int> virtual_;        // the number of books by the name of the library
    std::vector<Entry> entries_;
    int at_ = 0, top_ = 0, y_ = 1, h_ = 1;
};

// The title and the tags are always seen, what is between them scrolls, and the last line opens the card.
class BookPanel {
public:
    explicit BookPanel(App& app) : app_(app) {}
    void draw(int x, int y, int w, int h, bool active);
    bool handle(const Event& e);
    void click(int x, int y);
    void scroll(int rows) { top_ = std::max(0, top_ + rows); }      // draw() stops it at the end

private:
    struct Parts {
        Lines head, body, foot;
    };
    struct Link {
        std::string query;
        std::optional<int> row;         // of the scrolled part
    };
    Parts parts(const Json& card, const Row& row, int w, int h) const;

    App& app_;
    std::string book_;
    int top_ = 0, room_ = 1;
    std::optional<std::size_t> at_;     // the link under the keyboard; nothing: the button
    bool follow_ = false;
    std::vector<Link> links_;
    struct Place {
        int x, y;
        Line line;
    };
    std::vector<Place> places_;
    int button_y_ = -1;
};

}  // namespace dorli
