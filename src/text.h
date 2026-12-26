// The text of a book while it is parsed: UTF-32, so a position is a number of code points, as in Dornix Library.
// The names and the rules follow the methods of Python strings, because the results have to be the same.
#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace dorli {

using Text = std::u32string;
using TextView = std::u32string_view;

// Bytes that are not text in the encoding of a file are kept as lone surrogates, U+DC80 to U+DCFF. In UTF-8 they
// are characters for private use, the same as in json.h.
Text from_utf8(std::string_view text);
std::string to_utf8(TextView text);
Text ascii(std::string_view text);
// Such bytes are shown as "?".
std::string printable(std::string_view text);

bool is_space(char32_t c);
bool is_alpha(char32_t c);
bool is_upper(char32_t c);          // for letters
bool is_lower(char32_t c);
bool is_digit(char32_t c);          // decimal digits of any script
bool is_alnum(char32_t c);
inline bool is_word_char(char32_t c) { return c == U'_' || is_alnum(c); }
int digit_value(char32_t c);

Text lower(TextView s);
Text upper(TextView s);             // one to one: "ß" stays
Text casefold(TextView s);
Text nfc(TextView s);               // a letter and its accent become one character where there is one

TextView lstrip(TextView s);
TextView rstrip(TextView s);
TextView strip(TextView s);
TextView strip(TextView s, TextView chars);
inline bool is_blank(TextView s) { return strip(s).empty(); }

std::vector<Text> split_lines(TextView s);      // at "\n" only
std::vector<Text> split_words(TextView s);      // at white space
std::vector<Text> word_runs(TextView s);        // every \w+
Text join(const std::vector<Text>& parts, TextView between);
Text replace_all(TextView s, TextView what, TextView with);
bool ends_with_any(TextView s, std::initializer_list<TextView> ends);
Text expand_tabs(TextView s, std::size_t width);

inline char32_t ascii_lower(char32_t c) { return c >= U'A' && c <= U'Z' ? c + 32 : c; }
// The place of an ASCII text in s, whatever its case; npos if it is not there.
std::size_t find_ascii(TextView s, std::string_view what, std::size_t from = 0);
bool starts_ascii(TextView s, std::string_view what, std::size_t at = 0);

// "&eacute;&#8212;" -> "é—", by the rules of HTML 5.
Text unescape_html(TextView s);
bool is_entity(TextView name);        // "eacute;", and the old ones without a semicolon too
// Everything from "<" to ">" with something between them is replaced.
Text replace_tags(TextView s, TextView with);
// "%D0%B0" -> "а"
Text unquote(TextView s);

// Paths inside an archive.
Text path_dir(TextView path);
Text path_join(TextView folder, TextView path);
Text path_normal(TextView path);

}  // namespace dorli
