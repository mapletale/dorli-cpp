// The dictionary form of a word: "went" -> "go", "книгами" -> "книга", "yeux" -> "oeil".
//
// There is no list of all the forms here, only the endings of three languages and the words that follow no rule. The
// rules offer more than there is ("книгами" -> "книга", "книго", "книгь"): what is not a headword of the dictionary is
// dropped by the caller, the best guesses come first.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "text.h"

namespace dorli {

// How words are compared: without stress marks, capitals, the dots of "ё" and other hyphens.
Text word_key(TextView word);
enum class Script { none, latin, cyrillic };
Script script_of(TextView text);                // by the first letter that tells

// Both take a word_key(). irregular_forms: from the tables only, these are certain.
std::vector<Text> irregular_forms(const Text& word);
// lang: "en", "ru", "fr"; nothing for the others. The most likely first, without the word itself.
std::vector<Text> base_forms(const Text& word, std::string_view lang);

}  // namespace dorli
