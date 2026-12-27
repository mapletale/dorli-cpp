#include "dictionaries.h"

#include <algorithm>
#include <memory>
#include <system_error>
#include <unordered_set>

#include "archive.h"
#include "compressed.h"
#include "encodings.h"
#include "regex.h"
#include "search.h"
#include "sha512.h"
#include "sqlite.h"
#include "translation.h"
#include "wordforms.h"

namespace dorli {

namespace {

constexpr const char* format_version = "1";
constexpr std::size_t max_size = std::size_t{1} << 30;      // a dictionary that is larger when unpacked is refused
constexpr std::size_t most_words = 4;                       // headwords shown for one word
constexpr const char* no_dictionary = to_translate("this is not a dictionary");
constexpr const char* is_empty = to_translate("the dictionary is empty");
constexpr const char* catalogue = "https://freedict.org/freedict-database.json";

struct Language {
    std::string_view three, two, name;                      // ISO 639-3, ISO 639-1, in the language itself
};
constexpr Language languages_of_the_world[] = {
    {"eng", "en", "English"}, {"rus", "ru", "Русский"}, {"fra", "fr", "Français"}, {"deu", "de", "Deutsch"},
    {"spa", "es", "Español"}, {"ita", "it", "Italiano"}, {"por", "pt", "Português"}, {"pol", "pl", "Polski"},
    {"nld", "nl", "Nederlands"}, {"swe", "sv", "Svenska"}, {"nor", "no", "Norsk"}, {"dan", "da", "Dansk"},
    {"fin", "fi", "Suomi"}, {"ces", "cs", "Čeština"}, {"slk", "sk", "Slovenčina"}, {"hun", "hu", "Magyar"},
    {"tur", "tr", "Türkçe"}, {"ell", "el", "Ελληνικά"}, {"bul", "bg", "Български"}, {"ukr", "uk", "Українська"},
    {"hrv", "hr", "Hrvatski"}, {"srp", "sr", "Српски"}, {"slv", "sl", "Slovenščina"}, {"lat", "la", "Latina"},
    {"lit", "lt", "Lietuvių"}, {"lav", "lv", "Latviešu"}, {"est", "et", "Eesti"}, {"ron", "ro", "Română"},
    {"cat", "ca", "Català"}, {"ara", "ar", "العربية"}, {"heb", "he", "עברית"}, {"jpn", "ja", "日本語"},
    {"zho", "zh", "中文"}, {"kor", "ko", "한국어"}, {"hin", "hi", "हिन्दी"}, {"san", "sa", "Saṃskṛta"},
    {"gle", "ga", "Gaeilge"}, {"gla", "gd", "Gàidhlig"}, {"cym", "cy", "Cymraeg"}, {"bre", "br", "Brezhoneg"},
    {"isl", "is", "Íslenska"}, {"afr", "af", "Afrikaans"}, {"swh", "sw", "Kiswahili"}, {"kur", "ku", "Kurdî"},
    {"ind", "id", "Bahasa Indonesia"}, {"epo", "eo", "Esperanto"}, {"oci", "oc", "Occitan"},
    {"mkd", "mk", "Македонски"}, {"bel", "be", "Беларуская"}, {"kat", "ka", "ქართული"}, {"hye", "hy", "Հայերեն"},
    {"nob", "no", "Bokmål"}};

// As DSL files name them.
constexpr std::pair<std::string_view, std::string_view> dsl_languages[] = {
    {"english", "en"}, {"russian", "ru"}, {"french", "fr"}, {"german", "de"}, {"spanish", "es"}, {"italian", "it"},
    {"ukrainian", "uk"}, {"polish", "pl"}, {"portuguese", "pt"}, {"latin", "la"}, {"germannewspelling", "de"},
    {"spanishmodernsort", "es"}, {"spanishtraditionalsort", "es"}, {"dutch", "nl"}, {"turkish", "tr"}};

const Language* find_language(std::string_view code) {
    for (const Language& l : languages_of_the_world) {
        if (l.three == code || l.two == code) return &l;
    }
    return nullptr;
}

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    return out;
}

// Languages from a name such as "freedict-eng-rus".
std::pair<std::string, std::string> languages_in(const std::string& name) {
    static const Regex two("(?<![a-z])([a-z]{2,3})[-_ ]([a-z]{2,3})(?![a-z])", "i");
    const Text text = from_utf8(name);
    for (std::size_t from = 0; const auto m = two.search(text, from); from = m->end()) {
        const std::string a = language_code(to_utf8((*m)[1])), b = language_code(to_utf8((*m)[2]));
        if (!a.empty() && !b.empty()) return {a, b};
    }
    return {};
}

std::string one_line(TextView text) { return to_utf8(join(split_words(text), U" ")); }

// Lines as Python's splitlines() gives them: at every kind of line end, without an empty one at the end.
class LineReader {
public:
    explicit LineReader(TextView text) : left_(text) {}
    std::optional<TextView> next() {
        if (left_.empty()) return std::nullopt;
        const std::size_t end = std::min(left_.find_first_of(ends), left_.size());
        const TextView line = left_.substr(0, end);
        left_.remove_prefix(end);
        if (!left_.empty()) left_.remove_prefix(left_.starts_with(U"\r\n") ? 2 : 1);
        return line;
    }

private:
    static constexpr TextView ends = U"\n\r\v\f\x1c\x1d\x1e\u0085\u2028\u2029";
    TextView left_;
};

// ---------------------------------------------------------------- the text of an article
const Regex& break_tag() {
    static const Regex re(R"(<(?:br|hr|p|/p|div|/div|/li|/tr|/dd|/dt|/h[0-9]|ar|/k|/def|dtrn)\b[^>]*>)", "i");
    return re;
}
const Regex& any_tag() {
    static const Regex re("</?[A-Za-z!?][^>]*>");
    return re;
}

Text joined_items(const std::vector<Text>& items, bool numbers) {
    std::vector<std::vector<Text>> out;
    for (const Text& i : items) {
        std::vector<Text> lines;
        for (const Text& l : split_lines(any_tag().replace(break_tag().replace(i, U"\n"), U""))) {
            if (!is_blank(l)) lines.emplace_back(rstrip(l));
        }
        if (!lines.empty()) out.push_back(std::move(lines));
    }
    // Short items, as FreeDict writes synonyms, become one line.
    if (numbers && std::all_of(out.begin(), out.end(), [](const auto& i) { return i.size() == 1 && i[0].size() < 40; })) {
        std::vector<Text> line;
        std::size_t size = 0;
        bool spaces = false;
        for (const auto& i : out) {
            line.push_back(join(split_words(i[0]), U" "));
            size += line.back().size();
            spaces = spaces || line.back().find(U' ') != Text::npos;
        }
        if (size < 100) return U"\n" + join(line, spaces ? U"; " : U", ") + U"\n";
    }
    std::vector<Text> lines;
    for (std::size_t n = 0; n < out.size(); ++n) {
        const Text sign = !numbers ? U"\u2022 " : out.size() > 1 ? from_utf8(std::to_string(n + 1) + ". ") : Text();
        for (std::size_t k = 0; k < out[n].size(); ++k) lines.push_back((k == 0 ? sign : Text(sign.size(), U' ')) + out[n][k]);
    }
    return U"\n" + join(lines, U"\n") + U"\n";
}

// HTML lists as lines: "1. ..." and what belongs to an item under it.
Text without_lists(TextView text) {
    static const Regex tags(R"(<(/?)(ol|ul|li)\b[^>]*>)", "i");
    struct List {
        std::vector<Text> items = {{}};         // HTML without lists
        bool numbers = false;
    };
    std::vector<List> open(1);
    const auto close = [&] {
        const Text done = joined_items(open.back().items, open.back().numbers);
        open.pop_back();
        open.back().items.back() += done;
    };
    std::size_t from = 0;
    while (const auto m = tags.search(text, from)) {
        open.back().items.back() += text.substr(from, m->start() - from);
        from = m->end();
        const Text tag = lower((*m)[2]);
        if ((*m)[1].empty()) {
            if (tag == U"li") {
                open.back().items.emplace_back();
            } else {
                open.push_back({{{}}, tag == U"ol"});
            }
        } else if (tag != U"li" && open.size() > 1) {
            close();
        }
    }
    open.back().items.back() += text.substr(from);
    while (open.size() > 1) close();            // the ones that are not closed
    return join(open.back().items, U"\n");
}

bool is_marked(char32_t kind) { return TextView(U"ghxkw").find(kind) != TextView::npos; }

// ---------------------------------------------------------------- where the parts of a dictionary are
class Files {
public:
    explicit Files(const Path& folder) : folder_(folder) {}
    // An archive. The folders in it say nothing.
    Files(const std::string& name, std::string data) {
        if (lower_ascii(name).ends_with(".zip")) {
            Zip zip(data, max_size);
            for (const Zip::Item& i : zip.items()) {
                if (!i.name.empty() && i.name.back() != '/') members_[base_name(i.name)] = zip.read_item(i, max_size);
            }
            return;
        }
        whole_ = std::make_shared<std::string>(decompressed(std::move(data), max_size));
        for (TarFile& f : tar_files(*whole_)) members_[base_name(f.name)] = f.data;
    }

    // The first dictionary of an archive.
    std::string find() const {
        for (const auto& [name, data] : members_) {
            const std::string low = lower_ascii(name);
            if ((low.ends_with(".ifo") || low.ends_with(".dsl") || low.ends_with(".dsl.dz") || low.ends_with(".index")) &&
                low.find("_abrv.dsl") == low.npos) {
                return name;
            }
        }
        throw DictError(to_translate("there is no dictionary in the archive"));
    }

    // The contents of a file that may be compressed: x.idx, x.idx.gz, x.dict.dz.
    std::optional<std::string> read(const std::string& name) const {
        for (const char* end : {"", ".gz", ".dz"}) {
            if (auto data = raw(name + end)) return decompressed(std::move(*data), max_size);
        }
        return std::nullopt;
    }
    std::string need(const std::string& name) const {
        if (auto data = read(name)) return std::move(*data);
        throw DictError(filled(tr("there is no file %s next to it"), {printable(name)}));
    }

private:
    static std::string base_name(std::string name) {
        std::replace(name.begin(), name.end(), '\\', '/');
        return name.substr(name.rfind('/') + 1);
    }

    // The letters of a name may be of another case in another file.
    std::optional<std::string> raw(const std::string& name) const {
        if (!folder_) {
            for (const auto& [member, data] : members_) {
                if (member == name || lower_ascii(member) == lower_ascii(name)) return std::string(data.view());
            }
            return std::nullopt;
        }
        std::optional<Path> found;
        if (file_exists(*folder_ / path_of(name))) {
            found = *folder_ / path_of(name);
        } else {
            for (const Path& p : list_files(*folder_)) {
                if (lower_ascii(utf8_of(p)) == lower_ascii(name)) found = *folder_ / p;
            }
        }
        if (!found) return std::nullopt;
        if (static_cast<std::uint64_t>(file_stamp(*found).size) > max_size) throw DictError(to_translate("the file is too large"));
        return read_file(*found);
    }

    // Of a ZIP archive the member itself, of a tar archive a place in it.
    struct Member {
        std::string own;
        std::string_view part;
        Member() = default;
        Member& operator=(std::string data) {
            own = std::move(data);
            return *this;
        }
        Member& operator=(std::string_view data) {
            part = data;
            return *this;
        }
        std::string_view view() const { return own.empty() ? part : std::string_view(own); }
    };
    std::optional<Path> folder_;
    std::shared_ptr<std::string> whole_;
    std::map<std::string, Member> members_;
};

// ---------------------------------------------------------------- writing
// The new dictionary, made beside its place.
class Maker {
public:
    Maker(Disk& disk, const Path& folder, const WordProgress& progress)
        : disk_(disk), folder_(folder), file_(folder / "new.tmp"), progress_(progress) {
        disk.make_dirs(folder);
        for (const Path& p : list_files(folder)) {          // of a program that was stopped
            if (is_leftover(p)) disk.remove(folder / p);
        }
        db_.emplace(file_, Database::Use::making);
        db_->execute("BEGIN; CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT); CREATE TABLE articles(id INTEGER PRIMARY KEY, text TEXT);"
                     "CREATE TABLE words(key TEXT, word TEXT, article INTEGER)");
    }
    ~Maker() {
        db_.reset();
        std::error_code e;
        std::filesystem::remove(file_, e);
    }
    Maker(const Maker&) = delete;
    Maker& operator=(const Maker&) = delete;

    std::size_t total = 0;                                  // articles, for the progress
    DictionaryFacts facts;
    std::string about;

    void take(const std::vector<std::string>& heads, const std::string& text) {
        if (count_ % 500 == 0 && progress_ && !progress_(count_, total)) throw Stopped{};
        ++count_;
        std::vector<std::string> words;
        for (const std::string& h : heads) {
            std::string word = printable(one_line(from_utf8(h)));
            if (!word.empty() && std::find(words.begin(), words.end(), word) == words.end()) words.push_back(std::move(word));
        }
        if (text.empty() || words.empty()) return;
        ++words_;
        (db_->query("INSERT INTO articles VALUES (?, ?)") << count_ << printable(text)).run();
        for (const std::string& w : words) {
            (db_->query("INSERT INTO words VALUES (?, ?, ?)") << to_utf8(word_key(from_utf8(w))) << w << count_).run();
        }
    }

    // stem: the name of the file. Returns the finished file.
    Path finish(const std::string& stem) {
        if (words_ == 0) throw DictError(is_empty);
        db_->execute("CREATE INDEX words_key ON words(key)");
        if (facts.name.empty()) facts.name = stem;
        auto guess = languages_in(stem);
        if (guess.first.empty()) guess = languages_in(facts.name);
        if (facts.source.empty()) facts.source = guess.first;
        if (facts.target.empty()) facts.target = guess.second;
        const std::pair<const char*, std::string> meta[] = {{"name", facts.name}, {"about", about}, {"source", facts.source},
                                                            {"target", facts.target}, {"words", std::to_string(words_)},
                                                            {"format", format_version}};
        for (const auto& [key, value] : meta) (db_->query("INSERT INTO meta VALUES (?, ?)") << key << printable(value)).run();
        db_->commit();
        db_.reset();
        const Path place = place_for(stem);
        disk_.replace(file_, place);
        disk_.sync_dir(folder_);
        return place;
    }

private:
    // A newer version takes the place of the old one, but not of another dictionary with the same name of the file.
    Path place_for(const std::string& stem) const {
        static const Regex other("[^" DORLI_RE_W ".-]+");
        Text base = other.replace(from_utf8(stem), U"_").substr(0, 60);
        base = strip(base, U"._");
        if (base.empty()) base = U"dictionary";
        for (int n = 1;; ++n) {
            const Path out = folder_ / path_of(to_utf8(base) + (n > 1 ? "-" + std::to_string(n) : "") + ".sqlite");
            if (!file_exists(out)) return out;
            try {
                if (Dictionary(out).name == printable(facts.name)) return out;
            } catch (const DictError&) {
                return out;
            }
        }
    }

    Disk& disk_;
    Path folder_, file_;
    const WordProgress& progress_;
    std::optional<Database> db_;
    std::int64_t count_ = 0, words_ = 0;
};

std::string text_from(std::string_view data) { return to_utf8(decode_text(data, "utf-8", OnError::replace)); }

// ---------------------------------------------------------------- StarDict
std::uint64_t big_endian(std::string_view data, std::size_t at, std::size_t bytes) {
    std::uint64_t out = 0;
    for (std::size_t i = 0; i < bytes; ++i) out = out << 8 | static_cast<unsigned char>(data[at + i]);
    return out;
}

std::string_view part_of(std::string_view data, std::uint64_t at, std::uint64_t size) {
    return at >= data.size() ? std::string_view() : data.substr(static_cast<std::size_t>(at), static_cast<std::size_t>(std::min<std::uint64_t>(size, data.size())));
}

// The text of an article that consists of typed fields.
std::string fields(std::string_view raw, TextView types) {
    std::string out;
    const bool typed = !types.empty();
    std::size_t at = 0;
    while (at < raw.size() && (!typed || !types.empty())) {
        char32_t kind = 0;
        bool last = false;
        if (typed) {
            kind = types.front();
            types.remove_prefix(1);
            last = types.empty();
        } else {
            kind = static_cast<unsigned char>(raw[at++]);
        }
        if (is_upper(kind)) {                   // pictures and sounds
            if (last || at + 4 > raw.size()) break;
            at += 4 + static_cast<std::size_t>(big_endian(raw, at, 4));
            continue;
        }
        const std::size_t end = last ? raw.size() : std::min(raw.find('\0', at), raw.size());
        const Text whole = decode_text(raw.substr(at, end - at), "utf-8", OnError::replace);
        const Text text(strip(whole, TextView(U"\0", 1)));
        at = end + 1;
        std::string line;
        if (kind == U't') {                     // the sound of the word
            line = "[" + to_utf8(strip(text, U"[]/ ")) + "]";
        } else if (kind != U'r') {
            line = plain_article(text, is_marked(kind) ? kind : U'm');
        }
        if (!line.empty()) out += (out.empty() ? "" : "\n") + line;
    }
    return out;
}

void read_stardict(const Files& files, const std::string& name, Maker& to) {
    std::map<Text, Text> info;
    const Text ifo = decode_text(files.need(name), "utf-8-sig", OnError::replace);
    LineReader lines(ifo);
    if (const auto first = lines.next(); !first || !first->starts_with(U"StarDict's dict ifo file")) throw DictError(no_dictionary);
    while (const auto line = lines.next()) {
        const std::size_t equal = line->find(U'=');
        if (equal != line->npos) info[Text(line->substr(0, equal))] = line->substr(equal + 1);
    }
    const std::string base = name.substr(0, name.size() - 4);
    const std::string index = files.need(base + ".idx"), data = files.need(base + ".dict"), more = files.read(base + ".syn").value_or("");
    const std::size_t wide = strip(info[U"idxoffsetbits"]) == U"64" ? 8 : 4;
    struct Entry {
        std::size_t word;
        std::uint64_t at, size;
    };
    std::vector<Entry> found;
    for (std::size_t at = 0; at < index.size();) {
        const std::size_t end = index.find('\0', at);
        if (end == index.npos || end + 1 + wide + 4 > index.size()) break;
        found.push_back({at, big_endian(index, end + 1, wide), big_endian(index, end + 1 + wide, 4)});
        at = end + 1 + wide + 4;
    }
    if (found.empty()) throw DictError(is_empty);
    std::multimap<std::uint64_t, std::string> synonyms;
    for (std::size_t at = 0; at < more.size();) {
        const std::size_t end = more.find('\0', at);
        if (end == more.npos || end + 5 > more.size()) break;
        synonyms.emplace(big_endian(more, end + 1, 4), text_from(std::string_view(more).substr(at, end - at)));
        at = end + 5;
    }
    to.total = found.size();
    if (to.facts.name.empty()) to.facts.name = to_utf8(strip(info[U"bookname"]));
    for (const std::string& part : {plain_article(info[U"description"], U'h'), to_utf8(info[U"author"]), to_utf8(info[U"website"])}) {
        if (!part.empty()) to.about += (to.about.empty() ? "" : "\n") + part;
    }
    const Text types(strip(info[U"sametypesequence"]));
    for (std::size_t i = 0; i < found.size(); ++i) {
        std::vector<std::string> heads = {text_from(index.c_str() + found[i].word)};
        const auto [from, end] = synonyms.equal_range(i);
        for (auto s = from; s != end; ++s) heads.push_back(s->second);
        to.take(heads, fields(part_of(data, found[i].at, found[i].size), types));
    }
}

// ---------------------------------------------------------------- dictd
std::uint64_t dictd_number(TextView text) {
    static constexpr TextView digits = U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::uint64_t out = 0;
    for (const char32_t c : strip(text)) {
        const std::size_t n = digits.find(c);
        if (n == digits.npos) throw DictError(no_dictionary);
        out = std::min<std::uint64_t>(out * 64 + n, max_size * 2);
    }
    return out;
}

void read_dictd(const Files& files, const std::string& name, Maker& to) {
    const Text index = decode_text(files.need(name), "utf-8", OnError::replace);
    const std::string data = files.need(name.substr(0, name.size() - 6) + ".dict");
    struct Entry {
        Text word;
        std::uint64_t at, size;
    };
    std::vector<Entry> found;
    LineReader lines(index);
    while (const auto line = lines.next()) {
        std::vector<TextView> parts;
        for (std::size_t from = 0;;) {
            const std::size_t end = line->find(U'\t', from);
            parts.push_back(line->substr(from, end == line->npos ? end : end - from));
            if (end == line->npos) break;
            from = end + 1;
        }
        if (parts.size() < 3) continue;
        const std::uint64_t at = dictd_number(parts[1]), size = dictd_number(parts[2]);
        if (parts[0].starts_with(U"00-database") || parts[0].starts_with(U"00database")) {
            const Text text = decode_text(part_of(data, at, size), "utf-8", OnError::replace);
            if (parts[0].find(U"short") != TextView::npos) {
                // The last line is the name, the ones before it say what this article is.
                for (const Text& l : split_lines(text)) {
                    if (!is_blank(l)) to.facts.name = to_utf8(strip(l));
                }
            } else if (parts[0].find(U"info") != TextView::npos) {
                to.about = plain_article(text);
            }
            continue;
        }
        found.push_back({Text(parts.size() > 3 ? parts[3] : parts[0]), at, size});
    }
    if (found.empty()) throw DictError(is_empty);
    to.total = found.size();
    for (const Entry& e : found) {
        const Text text = decode_text(part_of(data, e.at, e.size), "utf-8", OnError::replace);
        // Most articles begin with the word itself.
        const std::size_t end = std::min(text.find(U'\n'), text.size());
        const TextView first = TextView(text).substr(0, end), rest = TextView(text).substr(std::min(end + 1, text.size()));
        const TextView head = first.substr(0, first.find_first_of(U"/<"));
        const bool repeated = !is_blank(rest) && word_key(head) == word_key(e.word);
        to.take({to_utf8(e.word)}, plain_article(repeated ? Text(rest) : text));
    }
}

// ---------------------------------------------------------------- DSL
Text dsl_text(std::string data) {
    // Lingvo writes UTF-16, sometimes without the mark at the start.
    const bool marked = data.starts_with("\xff\xfe") || data.starts_with("\xfe\xff"), wide = data.size() > 1 && data[1] == '\0';
    if ((marked || wide) && data.size() % 2) data.pop_back();       // half of a character
    if (wide && !marked) return decode_text(data, "utf-16-le", OnError::replace);
    return decode_file(data).text;
}

// A headword as people type it: without {marks}; what is in brackets may be left out.
std::vector<std::string> dsl_words(const Text& line) {
    static const Regex marks(R"(\{[^}]*\})"), in_brackets(R"(\([^)]*\))"), brackets("[()]");
    constexpr char32_t hidden = 0x200000;           // characters after "\" are not signs
    Text text;
    const Text plain = marks.replace(line, U"");
    for (std::size_t i = 0; i < plain.size(); ++i) {
        const bool escape = plain[i] == U'\\' && i + 1 < plain.size();
        text += escape ? plain[++i] + hidden : plain[i];
    }
    std::vector<std::string> out;
    for (const Text& way : {brackets.replace(text, U""), in_brackets.replace(text, U"")}) {
        Text word = join(split_words(way), U" ");
        for (char32_t& c : word) c = c >= hidden ? c - hidden : c;
        std::string found = to_utf8(word);
        if (!found.empty() && (out.empty() || out[0] != found)) out.push_back(std::move(found));
    }
    return out;
}

std::string dsl_article(const Text& body, const Text& word) {
    static const Regex sound(R"((?<!\\)\[s\].*?\[/s\])", "s"), tag(R"((?<!\\)\[/?[^\]\[]*\])"), note(R"(\{\{.*?\}\})", "s"), link("<<(.*?)>>"),
        escape(R"(\\(.))");
    Text text = tag.replace(sound.replace(body, U""), U"");
    text = link.replace(note.replace(text, U""), [](const Match& m) { return Text(m[1]); });
    text = replace_all(text, U"~", replace_all(word, U"\\", U""));
    return plain_article(escape.replace(text, [](const Match& m) { return Text(m[1]); }));
}

void read_dsl(const Files& files, const std::string& name, Maker& to) {
    static const Regex setting("#([" DORLI_RE_W "]+)\\s+\"?(.*?)\"?\\s*\\z"), margin(R"(^\[m([0-9])\])");
    const Text text = dsl_text(files.need(name));
    std::map<Text, std::string> head;
    LineReader first(text), lines(text), all(text);
    for (int i = 0; i < 50; ++i) {
        auto line = first.next();
        if (!line) break;
        if (line->starts_with(U'\ufeff')) line->remove_prefix(1);
        if (const auto m = setting.match(*line)) head[upper((*m)[1])] = to_utf8((*m)[2]);
    }
    if (head.empty()) throw DictError(no_dictionary);
    to.total = 1;
    const auto is_word = [](TextView line) { return !line.empty() && TextView(U"#\t \ufeff").find(line[0]) == TextView::npos && !is_blank(line); };
    while (const auto line = all.next()) to.total += is_word(*line);
    if (to.facts.name.empty()) to.facts.name = head[U"NAME"];
    for (const auto& [language, code] : dsl_languages) {
        if (to.facts.source.empty() && lower_ascii(head[U"INDEX_LANGUAGE"]) == language) to.facts.source = code;
        if (to.facts.target.empty() && lower_ascii(head[U"CONTENTS_LANGUAGE"]) == language) to.facts.target = code;
    }
    std::vector<Text> words, body;
    const auto done = [&] {
        if (words.empty() || body.empty()) return;
        std::vector<std::string> heads;
        for (const Text& w : words) {
            for (std::string& way : dsl_words(w)) heads.push_back(std::move(way));
        }
        to.take(heads, dsl_article(join(body, U"\n"), words[0]));
    };
    while (const auto line = lines.next()) {
        if (line->starts_with(U'\t') || line->starts_with(U' ')) {
            body.push_back(margin.replace(strip(*line), [](const Match& m) { return Text(static_cast<std::size_t>(digit_value(m[1][0])), U' '); }));
        } else if (is_word(*line)) {
            if (!body.empty()) {
                done();
                words.clear();
                body.clear();
            }
            words.emplace_back(strip(*line));
        }
    }
    done();
}

// ---------------------------------------------------------------- adding
constexpr const char* archives[] = {".tar.xz", ".tar.gz", ".tar.bz2", ".tgz", ".txz", ".tbz2", ".tar", ".zip"};

struct Reader {
    std::string_view end;
    void (*read)(const Files&, const std::string&, Maker&);
};
constexpr Reader readers[] = {{".ifo", read_stardict}, {".dsl", read_dsl}, {".dsl.dz", read_dsl}, {".index", read_dictd}};

template <class List>
std::string_view ending(const std::string& name, const List& list) {
    const std::string low = lower_ascii(name);
    for (const auto& e : list) {
        std::string_view end;
        if constexpr (requires { e.end; }) {
            end = e.end;
        } else {
            end = e;
        }
        if (low.ends_with(end)) return end;
    }
    return {};
}

Dictionary add(Disk& disk, const Path& folder, const Files& files, const std::string& name, const WordProgress& progress,
               const DictionaryFacts& facts) {
    const std::string_view end = ending(name, readers);
    if (end.empty()) throw DictError(no_dictionary);
    Maker maker(disk, folder, progress);
    maker.facts = facts;
    for (const Reader& r : readers) {
        if (r.end == end) r.read(files, name, maker);
    }
    // What the caller knows is better than what the file says.
    if (!facts.name.empty()) maker.facts.name = facts.name;
    return Dictionary(maker.finish(name.substr(0, name.size() - end.size())));
}

// All the ways a dictionary can be damaged as one kind of error.
template <class Action>
Dictionary checked(const Action& action) {
    try {
        return action();
    } catch (const CompressedError& e) {
        throw DictError(e.what());
    } catch (const ZipError&) {
        throw DictError(to_translate("the file is damaged"));
    } catch (const SqliteError& e) {            // a full disk
        throw DictError(e.what());
    } catch (const std::bad_alloc&) {
        throw DictError(to_translate("the file is too large"));
    }
}

// ---------------------------------------------------------------- looking up
std::size_t common(const Text& a, const Text& b) {
    return static_cast<std::size_t>(std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first - a.begin());
}

// Languages a word may belong to, by its letters and the language of the book.
std::vector<std::string> guess(const std::string& word, std::string_view book) {
    if (script_of(from_utf8(word)) == Script::cyrillic) return {"ru"};
    const std::string lang = lower_ascii(book.substr(0, 2));
    if (lang.empty() || lang == "ru") return {"en", "fr"};
    return {lang};
}

std::int64_t number_of(const Json& v) {
    try {
        return v.is_number() ? v.get<std::int64_t>() : v.is_string() ? std::stoll(v.get_ref<const std::string&>()) : 0;
    } catch (const std::exception&) {
        return 0;
    }
}

}  // namespace

std::string language_code(std::string_view code) {
    const Language* l = find_language(lower_ascii(code));
    return l ? std::string(l->two) : "";
}

std::string language_name(std::string_view code) {
    const Language* l = find_language(lower_ascii(code));
    return std::string(l ? l->name : code);
}

std::string plain_article(TextView given, char32_t kind) {
    static const Regex hidden(R"(<(style|script)\b.*?</\1>)", "is"), ends(R"(\s*\n\s*)"), cells("</t[dh]>", "i"),
        sounds("^((?:/[^/]+/, ){3}).*/\\z");
    Text text(given);
    if (is_marked(kind)) {
        text = hidden.replace(text, U"");
        if (kind == U'h') text = without_lists(cells.replace(ends.replace(text, U" "), U"  "));
        text = unescape_html(any_tag().replace(break_tag().replace(text, U"\n"), U""));
    }
    text = replace_all(replace_all(text, U"\r\n", U"\n"), U"\r", U"\n");
    std::vector<std::pair<std::size_t, Text>> out;
    std::size_t least = Text::npos;
    for (const Text& line : split_lines(text)) {
        const std::size_t lead = kind == U'g' ? 0 : std::min(line.find_first_not_of(U" \t"), line.size());
        Text words = join(split_words(line), U" ");
        if (words.empty() || words == U"\u2022") continue;
        least = std::min(least, lead);
        out.emplace_back(lead, std::move(words));
    }
    if (!out.empty() && kind == U'h') {         // FreeDict can give ten ways to say a word
        out[0].second = sounds.replace(out[0].second, [](const Match& m) { return Text(m[1].substr(0, m[1].size() - 2)); });
    }
    std::string all;
    for (const auto& [lead, line] : out) all += (all.empty() ? "" : "\n") + std::string(std::min<std::size_t>(6, lead - least), ' ') + to_utf8(line);
    return all;
}

bool is_dictionary_file(const std::string& name) { return !ending(name, readers).empty() || !ending(name, archives).empty(); }

Dictionary add_dictionary(Disk& disk, const Path& folder, const std::string& name, std::string archive, const WordProgress& progress,
                          const DictionaryFacts& facts) {
    return checked([&] {
        const Files files(name, std::move(archive));
        return add(disk, folder, files, files.find(), progress, facts);
    });
}

Dictionary add_dictionary(Disk& disk, const Path& folder, const Path& file, const WordProgress& progress, const DictionaryFacts& facts) {
    const std::string name = utf8_of(file.filename());
    if (!ending(name, archives).empty()) {
        if (static_cast<std::uint64_t>(file_stamp(file).size) > max_size) throw DictError(to_translate("the file is too large"));
        return add_dictionary(disk, folder, name, read_file(file), progress, facts);
    }
    return checked([&] { return add(disk, folder, Files(file.parent_path()), name, progress, facts); });
}

Dictionary::Dictionary(Path path) : file(std::move(path)), id(utf8_of(file.stem())) {
    std::map<std::string, std::string> meta;
    try {
        Database db(file, Database::Use::reading);
        for (Query q = db.query("SELECT key, value FROM meta"); q.next();) meta[q.text(0)] = q.text(1);
    } catch (const SqliteError& e) {
        throw DictError(e.what());
    }
    if (meta["format"] != format_version) throw DictError(no_dictionary);
    name = meta["name"].empty() ? id : meta["name"];
    about = meta["about"];
    source = meta["source"];
    target = meta["target"];
    words = static_cast<int>(number_of(meta["words"]));
}

std::map<Text, std::vector<Article>> Dictionary::exact(const std::vector<Text>& keys) const {
    std::map<Text, std::vector<Article>> out;
    try {
        Database db(file, Database::Use::reading);
        for (const Text& key : keys) {
            Query q = db.query("SELECT w.word, a.text FROM words w JOIN articles a ON a.id = w.article WHERE w.key = ? ORDER BY w.article");
            q << to_utf8(key);
            while (q.next()) {
                Article a{q.text(0), q.text(1)};
                auto& all = out[key];
                if (std::find(all.begin(), all.end(), a) == all.end()) all.push_back(std::move(a));
            }
        }
    } catch (const SqliteError& e) {
        throw DictError(e.what());
    }
    return out;
}

std::vector<Article> Dictionary::look_up(const std::string& word, std::string_view lang) const {
    const Text key = word_key(from_utf8(word));
    if (key.empty()) return {};
    std::vector<Text> forms = {key};
    for (const std::string& l : source.empty() ? guess(word, lang) : std::vector{source}) {
        for (Text& form : base_forms(key, l)) {
            if (std::find(forms.begin(), forms.end(), form) == forms.end()) forms.push_back(std::move(form));
        }
    }
    const auto found = exact(forms);
    // The word itself, then what is certain, then what looks most like it.
    const std::vector<Text> certain = irregular_forms(key);
    std::vector<Text> best;
    for (const Text& form : forms) {
        if (found.contains(form)) best.push_back(form);
    }
    const auto rank = [&](const Text& form) {
        const auto i = std::find(certain.begin(), certain.end(), form);
        if (form == key) return std::pair<int, std::ptrdiff_t>(0, 0);
        if (i != certain.end()) return std::pair<int, std::ptrdiff_t>(1, i - certain.begin());
        return std::pair<int, std::ptrdiff_t>(2, -static_cast<std::ptrdiff_t>(common(form, key)));
    };
    std::stable_sort(best.begin(), best.end(), [&](const Text& a, const Text& b) { return rank(a) < rank(b); });
    if (best.size() > most_words) best.resize(most_words);
    std::vector<Article> out;
    for (const Text& form : best) out.insert(out.end(), found.at(form).begin(), found.at(form).end());
    return out;
}

std::vector<std::string> Dictionary::similar(const std::string& word, int count) const {
    const Text key = word_key(from_utf8(word));
    std::vector<std::string> out;
    try {
        Database db(file, Database::Use::reading);
        for (std::size_t n = key.size(); n >= std::max<std::size_t>(2, key.size() / 2) && out.empty(); --n) {
            const std::string head = to_utf8(TextView(key).substr(0, n));
            Query q = db.query("SELECT word FROM words WHERE key >= ? AND key < ? ORDER BY key LIMIT ?");
            q << head << head + "\xF4\x8F\xBF\xBF" << count;
            while (q.next()) {
                std::string found = q.text(0);
                if (std::find(out.begin(), out.end(), found) == out.end()) out.push_back(std::move(found));
            }
        }
    } catch (const SqliteError& e) {
        throw DictError(e.what());
    }
    return out;
}

Dictionaries dictionaries_in(const Path& folder) {
    Dictionaries out;
    for (const Path& p : list_files(folder)) {
        if (p.extension() != ".sqlite") continue;
        try {
            out.good.emplace_back(folder / p);
        } catch (const DictError& e) {
            out.bad.emplace_back(p, e.what());
        }
    }
    std::stable_sort(out.good.begin(), out.good.end(), [](const Dictionary& a, const Dictionary& b) { return fold(a.name) < fold(b.name); });
    return out;
}

// ---------------------------------------------------------------- FreeDict
std::vector<FreeDictionary> free_dictionaries(const Net& net, const std::atomic<bool>& stop) {
    const Json all = net.json(catalogue, {}, stop);
    const auto text = [](const Json& from, const char* key) {
        const auto i = from.find(key);
        return i != from.end() && i->is_string() ? i->get<std::string>() : std::string();
    };
    std::vector<FreeDictionary> out;
    for (const Json& d : all.is_array() ? all : Json::array()) {
        if (!d.is_object()) continue;
        const std::string name = text(d, "name");
        const std::size_t minus = name.find('-');
        const auto releases = d.find("releases");
        if (minus == name.npos || name.find('-', minus + 1) != name.npos || releases == d.end() || !releases->is_array()) continue;
        const Json* last = nullptr;
        for (const Json& r : *releases) {
            if (!r.is_object() || text(r, "platform") != "stardict" || !text(r, "URL").starts_with("https://")) continue;
            if (!last || text(r, "date") > text(*last, "date")) last = &r;
        }
        if (!last) continue;
        const std::string sum = text(*last, "checksum");
        out.push_back({name, name.substr(0, minus), name.substr(minus + 1), text(*last, "URL"), lower_ascii(sum.substr(0, sum.find(' '))),
                       text(*last, "version"), number_of(d.value("headwords", Json())), number_of(last->value("size", Json()))});
    }
    if (out.empty()) throw NetError(to_translate("the answer cannot be understood"));
    return out;
}

std::string download(const Net& net, const FreeDictionary& what, const std::atomic<bool>& stop, const Net::Progress& progress) {
    std::string out = net.get(what.url, stop, max_size, progress ? progress : [](std::uint64_t, std::uint64_t) {});
    if (!what.sha512.empty() && sha512(out) != what.sha512) throw NetError(to_translate("the file arrived damaged, try again"));
    return out;
}

}  // namespace dorli
