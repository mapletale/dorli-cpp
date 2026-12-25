// UTF-8 text as the user sees it: whole characters (grapheme clusters), their width, words.
// Text is kept in UTF-8 everywhere; positions are byte offsets.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace dorli {

struct CodePoint {
    char32_t value;     // U+FFFD if the bytes are not valid UTF-8
    std::size_t size;   // bytes taken, at least 1
    bool valid;
};

// The code point at pos; pos must be less than text.size().
CodePoint decode(std::string_view text, std::size_t pos);
void append_utf8(std::string& out, char32_t cp);

// Bytes that a sequence with this first byte needs; 0 if no sequence can start with it.
std::size_t utf8_length(unsigned char first);

// The same text with every invalid byte replaced by U+FFFD.
std::string valid_utf8(std::string_view text);

// Bounds of the visible character after and before pos. pos must be such a bound itself.
std::size_t next_char(std::string_view text, std::size_t pos);
std::size_t prev_char(std::string_view text, std::size_t pos);
// The nearest bound at or before any byte offset.
std::size_t char_start(std::string_view text, std::size_t pos);

// Terminal columns of one visible character and of a whole text.
int char_width(std::string_view cluster);
int text_width(std::string_view text);

// How a visible character is drawn: itself, or a visible sign for control and invisible ones.
std::string shown(std::string_view cluster);

// Do terminals disagree about the width of this character? After it the cursor is placed anew.
bool uncertain_width(std::string_view cluster);

bool is_word(char32_t cp);
std::size_t word_left(std::string_view text, std::size_t pos);
std::size_t word_right(std::string_view text, std::size_t pos);

// The Latin letter on the same key as a letter of the Russian layout; other characters stay as they are.
char32_t to_latin(char32_t cp);

}  // namespace dorli
