// Finding out and reading the encodings of text files: UTF-8, UTF-16, Windows-1251, KOI8-R, CP866 and others.
#pragma once

#include <string>
#include <string_view>

#include "text.h"

namespace dorli {

enum class OnError {
    fail,       // DecodeError
    keep,       // the bytes become lone surrogates, see text.h
    replace,    // U+FFFD
};

struct DecodeError {};

// The name of a known encoding, whatever way it is written, or an empty string: "Windows-1251" -> "cp1251".
std::string codec_name(std::string_view name);

// codec: a name that codec_name() has returned.
Text decode_text(std::string_view data, std::string_view codec, OnError on_error);

bool is_utf8(std::string_view data);

std::string detect_codec(std::string_view data);

// The text and the encoding it was in. Bytes that are not text in it are kept.
struct Decoded {
    Text text;
    std::string codec;
};
Decoded decode_file(std::string_view data, std::string codec = "");

}  // namespace dorli
