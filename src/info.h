// What the readers of the facts share; see bookinfo.h.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "text.h"

namespace dorli {

// The facts while they are collected; read_info() puts them in order.
struct Info {
    Text title, series, number, year, lang, publisher, isbn, annotation;
    std::vector<Text> authors, sort, genres;
    int rating = 0;
    bool drm = false;

    std::vector<Text*> fields() { return {&title, &series, &number, &year, &lang, &publisher, &isbn, &annotation}; }
};

// The first four digits that stand alone.
Text year_of(TextView text);
// "3.0" -> "3"
Text whole(TextView number);

// Books that the program cannot show, only their facts. They throw BookError, XmlError and std::out_of_range.
void read_mobi(std::string_view data, Info& info);
void read_pdf(std::string_view data, Info& info);
void read_rtf(std::string_view data, Info& info);
std::string mobi_cover(std::string_view data);

}  // namespace dorli
