// The list of books: the search language, sorting and the categories for the panel with tags.
//
//     tolstoy war                 both words, in any of the main fields
//     "war and peace"             the exact phrase
//     tag:history                 a tag or a genre that contains the word
//     tag:"=War prose"            exactly this tag
//     rating:>=4  year:1860..1870 numbers
//     tag:none  series:any        the field is empty, is filled
//     notes:any  comment:word     books with bookmarks, highlights, comments; a word in them
//     -status:finished            everything except
//     tag:sf OR tag:fantasy       either; capital letters, "or" is an ordinary word
//     (tag:sf OR tag:fantasy) author:lem
//
// A query being typed is never an error: what is not finished yet does not limit the list.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dorli {

// A book in the list. Several tags, genres and names of files are one per line; authors have ", " between them.
struct Row {
    std::string id, title, authors, sort, series, number, year, format;
    double percent = 0;
    std::string status;
    int rating = 0;
    std::string added, opened;
    bool missing = false;       // no file of the book was found
    bool drm = false;
    std::string search;         // all that a word without a field is looked for in, see fold()
    std::string tags, genres, lang, publisher, isbn, note, files;
    int notes = 0;              // bookmarks and highlights
    std::string comments;
    int ai = 0, fame = 0;       // the opinion of an AI; 0 is none
    std::string age;
    std::string author_key, series_key, title_key;      // for sorting, see set_keys()
    double number_key = 0;
};

// Fills in the keys from the other fields.
void set_keys(Row& row);

// The same text for upper and lower case, and for "ё" and "е".
std::string fold(std::string_view text);

using RowTest = std::function<bool(const Row&)>;
// An empty function if the query does not limit anything.
RowTest compile_query(std::string_view query);
// The query that finds exactly this value of a field.
std::string exact_query(std::string_view field, std::string_view value);

enum class Order { author, title, series, format, percent, status, rating, ai, year, added, opened };
std::optional<Order> order_named(std::string_view name);
// Ties go by author, series and title. Empty values are always last. Ratings, percents and dates begin with the
// greatest one; reverse turns the order round.
void sort_rows(std::vector<const Row*>& rows, Order order, bool reverse = false);

struct Category {
    std::string value;
    int books = 0;
    std::string query;          // finds these books
};
struct Categories {
    std::string field;          // "tags", "genres", "author", "series", "lang", "format", "status", "rating"
    std::vector<Category> values;
};
std::vector<Categories> categories(const std::vector<const Row*>& rows);

}  // namespace dorli
