// The list of bookmarks, highlights and comments: of one book, or of the whole library.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app.h"

namespace dorli {

class BookNotes;

class NotesList {
public:
    // id: of one book, or empty for all of them. open: the notes of the book on the screen, which know where they are.
    NotesList(App& app, std::string id, BookNotes* open = nullptr);
    // Returns the book and the note to go to.
    std::optional<App::BookNote> run();

private:
    void load();
    void filter();
    bool matches(const Json& note, const std::string& kind) const;
    std::vector<std::pair<std::string, std::string>> kinds() const;     // and their names
    bool lost(const Json& note) const;
    const App::BookNote& selected() const { return *view_[static_cast<std::size_t>(at_)]; }
    std::optional<App::BookNote> on_mouse(const Event& e);
    void remove();
    void recolor();
    std::string field_of(const std::string& id, const char* field) const;       // of a card
    void draw();
    void draw_row(int y, const App::BookNote& item, bool selected);
    void draw_preview(int y, int end);

    App& app_;
    std::string id_;
    BookNotes* open_;
    std::map<std::string, Json> cards_;
    std::vector<App::BookNote> items_;
    std::vector<const App::BookNote*> view_;
    std::string kind_, query_;
    int at_ = 0, top_ = 0, rows_ = 1;
};

}  // namespace dorli
