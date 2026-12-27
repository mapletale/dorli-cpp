// The windows of the dictionaries: the translation of a word, and the list of the dictionaries of the user.
#pragma once

#include <optional>
#include <string>

namespace dorli {

class App;

// Shows the articles, and goes on with other words while the user asks for them. An empty text: asks for the word first.
// lang: of the book. row: of the screen, the window does not cover it.
void translate(App& app, std::string text, const std::string& lang = "", std::optional<int> row = std::nullopt);

// Downloads, adds, switches and deletes dictionaries.
void show_dictionaries(App& app);

}  // namespace dorli
