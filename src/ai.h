// The opinion of an AI about a book, asked for by hand.
//
// The program itself never talks to an AI. ai_request() makes a text that the user pastes into any AI chat; ai_answers()
// reads what the chat has answered, however it was copied; checked_assessment() checks every value. Only facts about
// the book are in the request: no tags, notes, ratings or files of the user.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json.h"
#include "layout.h"

namespace dorli {

inline constexpr std::size_t max_asked_books = 10;      // in one request: with more, the answers get short and poor

// A short code of the book, so that the answer finds its card. It says nothing about the file.
std::string ai_ref(const std::string& id);
// language: of the interface; the answer is written in it.
std::string ai_request(const std::vector<Json>& cards, std::string_view language);

// Is this pasted text meant for the card, and not for the filter of the list?
bool looks_like_answer(const std::string& text);

// The text is shown to the user.
class NoAnswer : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
struct AiAnswers {
    std::vector<Json> books;            // objects as the AI has written them
    bool cut = false;                   // the end is missing
};
// Text around the JSON and code fences do not matter. A copy of a whole chat can hold several answers: the last one for
// every book counts. Throws NoAnswer.
AiAnswers ai_answers(const std::string& text);

// The assessment that has just arrived, with the date of today; an empty object if nothing is said in it.
Json new_assessment(const Json& raw);
Json assessment_of(const Json& card);
// Title and author as the AI writes them.
std::string answer_name(const Json& raw);
// Does the answer speak of this book? By the title: used only if the code of the book is missing.
bool answer_is_about(const Json& raw, const Json& card);
// What the card can take from the assessment, fields and values. Only empty fields and new tags: an AI never replaces
// what the file or the user says.
std::vector<std::pair<std::string, Json>> ai_offers(const Json& card, const Json& assessment);

// ---------------------------------------------------------- showing
std::string short_opinion(const Json& assessment);              // "8/10, famous, 12+"
std::vector<Value> opinion_links(const Json& assessment);       // the same with the filters
std::string opinion_text(const Json& assessment);               // all of it, with headings for Ui::view_text()
Lines opinion_lines(const Json& assessment, int width);         // all of it for the card

}  // namespace dorli
