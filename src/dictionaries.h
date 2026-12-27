// Offline dictionaries: adding them from files, the catalogue of FreeDict, and looking words up.
//
// A dictionary of any format is turned into one SQLite file in the folder "dictionaries" of the library, the same as in
// Dornix Library:
//
//     meta(key, value)            name, source, target (languages), about, words, format
//     articles(id, text)          plain text of an article
//     words(key, word, article)   headwords; key is word_key(word)
//
// Formats: StarDict (.ifo), DSL of ABBYY Lingvo (.dsl, .dsl.dz), dictd (.index), and archives with them.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "disk.h"
#include "net.h"
#include "text.h"

namespace dorli {

// The text is shown to the user.
class DictError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// "eng" or "en" -> "en"; empty if the language is not known.
std::string language_code(std::string_view code);
// The name in the language itself: "ru" -> "Русский"; unknown codes stay as they are.
std::string language_name(std::string_view code);

struct Article {
    std::string word, text;
    bool operator==(const Article&) const = default;
};

// The file is opened for every search, so it can be deleted at any time.
class Dictionary {
public:
    explicit Dictionary(Path file);             // throws DictError

    Path file;
    std::string id;                             // the name of the file without its ending
    std::string name, about, source, target;
    int words = 0;

    // The word itself, then the words it can be a form of. lang: of the book. Throws DictError.
    std::vector<Article> look_up(const std::string& word, std::string_view lang = "") const;
    // Headwords that begin like the word, for the case when it is not there.
    std::vector<std::string> similar(const std::string& word, int count = 30) const;

private:
    std::map<Text, std::vector<Article>> exact(const std::vector<Text>& keys) const;
};

struct Dictionaries {
    std::vector<Dictionary> good;                               // by name
    std::vector<std::pair<Path, std::string>> bad;              // damaged ones, with the reason
};
Dictionaries dictionaries_in(const Path& folder);

// Can it be a file with a dictionary?
bool is_dictionary_file(const std::string& name);

struct DictionaryFacts {
    std::string name, source, target;           // what is empty is taken from the dictionary
};
// Returns false to stop: Stopped is thrown then.
using WordProgress = std::function<bool(std::size_t done, std::size_t total)>;
// Adds the dictionary to the folder. Throws DictError, DiskError and Stopped.
Dictionary add_dictionary(Disk& disk, const Path& folder, const Path& file, const WordProgress& progress = {}, const DictionaryFacts& facts = {});
// The same with an archive that is in memory. name: of its file.
Dictionary add_dictionary(Disk& disk, const Path& folder, const std::string& name, std::string archive, const WordProgress& progress = {},
                          const DictionaryFacts& facts = {});

// An article as plain lines. kind: the letter of StarDict, "h" is HTML, "m" is plain text.
std::string plain_article(TextView text, char32_t kind = U'm');

// What can be downloaded from FreeDict.
struct FreeDictionary {
    std::string id, source, target, url, sha512, version;
    std::int64_t words = 0, size = 0;
};
std::vector<FreeDictionary> free_dictionaries(const Net& net, const std::atomic<bool>& stop);
// The archive. Throws NetError and Stopped.
std::string download(const Net& net, const FreeDictionary& what, const std::atomic<bool>& stop, const Net::Progress& progress);

}  // namespace dorli
