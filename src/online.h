// The windows that look for facts about books on the internet.
#pragma once

#include <string>
#include <vector>

namespace dorli {

class App;

// Asks the sources about every book in turn. Returns the number of the changed cards.
int find_facts(App& app, const std::vector<std::string>& ids);
// Switches the sources on and off; the key for Google Books.
void choose_sources(App& app);

}  // namespace dorli
