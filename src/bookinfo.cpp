#include "bookinfo.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "books.h"
#include "encodings.h"
#include "info.h"
#include "parsing.h"
#include "regex.h"

namespace dorli {

using namespace parsing;

Text year_of(TextView text) {
    static const Regex year("(?<!" DORLI_RE_D ")" DORLI_RE_D "{4}(?!" DORLI_RE_D ")");
    const auto m = year.search(text);
    return m ? Text((*m)[0]) : Text();
}

Text whole(TextView number) {
    static const Regex zeros("\\.0+$");
    return zeros.replace(number, U"");
}

namespace {

// ---------------------------------------------------------------- common
struct Genre {
    std::string_view code, name;
};
constexpr Genre genres[] = {
#include "genres.inc"
};

// Three-letter codes of languages, as calibre and library catalogues write them.
constexpr std::pair<std::string_view, std::string_view> languages[] = {
    {"eng", "en"}, {"rus", "ru"}, {"fre", "fr"}, {"fra", "fr"}, {"ger", "de"}, {"deu", "de"}, {"spa", "es"}, {"ita", "it"},
    {"jpn", "ja"}, {"ukr", "uk"}, {"pol", "pl"}, {"por", "pt"}, {"chi", "zh"}, {"zho", "zh"}, {"cze", "cs"}, {"ces", "cs"},
    {"lat", "la"}, {"gre", "el"}, {"ell", "el"}, {"bel", "be"}, {"bul", "bg"}, {"swe", "sv"}, {"dut", "nl"}, {"nld", "nl"},
    {"fin", "fi"}, {"hun", "hu"}, {"tur", "tr"}, {"kor", "ko"}, {"heb", "he"}, {"ara", "ar"}, {"srp", "sr"}, {"hrv", "hr"},
    {"rum", "ro"}, {"ron", "ro"}, {"nor", "no"}, {"dan", "da"}, {"est", "et"}, {"lav", "lv"}, {"lit", "lt"}, {"geo", "ka"},
    {"kat", "ka"}};

// How the files of a format start.
constexpr std::pair<std::string_view, std::string_view> magics[] = {
    {"djvu", "AT&TFORM"}, {"doc", "\xD0\xCF\x11\xE0"}, {"rtf", "{\\rtf"}, {"chm", "ITSF"}};

bool is_junk(TextView text) {
    const Text low = lower(text);
    return low == U"unknown" || low == U"untitled" || low == U"none" || low == U"n/a";
}

Text surname_first(TextView name) {
    if (name.find(U',') != name.npos) return clean(replace_all(name, U",", U" "));
    std::vector<Text> words = split_words(name);
    if (!words.empty()) std::rotate(words.begin(), words.end() - 1, words.end());
    return join(words, U" ");
}

Text language(TextView code) {
    const Text bare(strip(code));
    const std::string low = to_utf8(lower(bare));
    for (const auto& [three, two] : languages) {
        if (low == three) return ascii(two);
    }
    return bare;
}

Text genre_name(TextView code) {
    const Text bare(strip(code));
    const std::string low = to_utf8(lower(bare));
    const auto* it = std::lower_bound(std::begin(genres), std::end(genres), low,
                                      [](const Genre& g, const std::string& c) { return g.code < c; });
    return it != std::end(genres) && it->code == low ? ascii(it->name) : bare;
}

Text without_html(TextView text) {
    static const Regex line_end("<(?:br|/p|/div|/li)(?![" DORLI_RE_W "])[^>]*>", "i");
    std::vector<Text> lines = split_lines(unescape_html(replace_tags(line_end.replace(text, U"\n"), U"")));
    for (Text& l : lines) l = clean(l);
    std::erase_if(lines, [](const Text& l) { return l.empty(); });
    return join(lines, U"\n");
}

Text without_control(TextView text) {
    Text out;
    bool cut = false;
    for (const char32_t c : text) {
        const bool control = c < 9 || (c >= 11 && c < 32) || (c >= 0x7F && c <= 0x9F);
        if (!control) {
            out += c;
        } else if (!cut) {
            out += U' ';
        }
        cut = control;
    }
    return out;
}

// Removes what converters write when they know nothing.
void tidy(Info& info) {
    static const Regex mail("[" DORLI_RE_S "]*<[^<>" DORLI_RE_S "]+@[^<>" DORLI_RE_S "]+>");
    static const Regex html("<[" DORLI_RE_W "]+[^>]*>");
    for (Text* field : info.fields()) *field = without_control(*field);
    for (auto* list : {&info.authors, &info.sort, &info.genres}) {
        for (Text& x : *list) x = without_control(x);
    }
    const std::vector<Text> authors = std::exchange(info.authors, {});
    std::vector<Text> sort = std::exchange(info.sort, {});
    if (sort.size() != authors.size()) sort.assign(authors.size(), {});
    for (std::size_t i = 0; i < authors.size(); ++i) {
        const Text author = clean(mail.replace(authors[i], U""));
        if (author.empty() || is_junk(author)) continue;
        if (std::find(info.authors.begin(), info.authors.end(), author) != info.authors.end()) continue;
        const Text key = clean(mail.replace(sort[i], U""));
        info.authors.push_back(author);
        info.sort.push_back(key.empty() || is_junk(key) ? surname_first(author) : key);
    }
    for (const Text& g : std::exchange(info.genres, {})) {
        Text name = clean(g);
        if (name.empty() || std::find(info.genres.begin(), info.genres.end(), name) != info.genres.end()) continue;
        info.genres.push_back(std::move(name));
    }
    for (Text* field : info.fields()) {
        *field = Text(strip(*field));
        if (is_junk(*field)) field->clear();
    }
    info.lang = language(info.lang);
    if (html.test(info.annotation)) info.annotation = without_html(info.annotation);
}

Text stem(TextView name) {
    static const Regex ends("(?:\\.fb2)?\\.[^." DORLI_RE_S "]{1,8}$", "i");
    const Text path = replace_all(name, U"\\", U"/");
    return ends.replace(TextView(path).substr(path.rfind(U'/') + 1), U"");
}

Info guess(TextView name) {
    static const Regex dash("[" DORLI_RE_S "]+[-\u2013\u2014][" DORLI_RE_S "]+");
    static const Regex and_sign("[;,&][" DORLI_RE_S "]*");
    static const Regex series("^[\\[(]?(.*?)[" DORLI_RE_S "#]*(" DORLI_RE_D "{1,3})[\\])]?$");
    const auto pieces = [](const Regex& re, TextView text) {
        std::vector<Text> out = re.split(text);
        for (Text& p : out) p = Text(strip(p));
        std::erase_if(out, [](const Text& p) { return p.empty(); });
        return out;
    };
    Info out;
    const Text text = clean(replace_all(stem(name), U"_", U" "));
    std::vector<Text> parts = pieces(dash, text);
    if (parts.size() < 2) {
        out.title = text.empty() ? Text(name) : text;
        return out;
    }
    out.authors = pieces(and_sign, parts[0]);
    if (parts.size() >= 3) {
        const auto m = series.match(parts[1]);
        if (m && !(*m)[1].empty()) {
            out.series = Text(strip((*m)[1]));
            std::size_t n = 0;
            for (const char32_t c : (*m)[2]) n = n * 10 + static_cast<std::size_t>(digit_value(c));
            out.number = decimal(n);
            parts.erase(parts.begin() + 1);
        }
    }
    parts.erase(parts.begin());
    out.title = join(parts, U" - ");
    return out;
}

std::vector<std::string> utf8_list(const std::vector<Text>& list) {
    std::vector<std::string> out;
    for (const Text& x : list) out.push_back(to_utf8(x));
    return out;
}

BookInfo in_utf8(const Info& info) {
    BookInfo out;
    out.title = to_utf8(info.title);
    out.authors = utf8_list(info.authors);
    out.sort = utf8_list(info.sort);
    out.series = to_utf8(info.series);
    out.number = to_utf8(info.number);
    out.year = to_utf8(info.year);
    out.lang = to_utf8(info.lang);
    out.publisher = to_utf8(info.publisher);
    out.isbn = to_utf8(info.isbn);
    out.genres = utf8_list(info.genres);
    out.annotation = to_utf8(info.annotation);
    out.rating = info.rating;
    out.drm = info.drm;
    return out;
}

// ---------------------------------------------------------------- FB2
struct Head {
    std::optional<Xml> xml;
    Text text;
};

// The <description> of an FB2 file, without parsing the book.
Head fb2_head(std::string_view data) {
    static constexpr std::string_view end = "</description>";
    Head out;
    const std::size_t at = data.find(end);
    if (at != data.npos) {
        out.text = xml_text(data.substr(0, at));
    } else {
        out.text = xml_text(data);          // UTF-16, or a file without a description
        const std::size_t cut = out.text.find(ascii(end));
        if (cut == out.text.npos) return out;
        out.text.resize(cut);
    }
    out.text += U"</description></FictionBook>";
    try {
        out.xml.emplace(TextView(out.text));
    } catch (const XmlError&) {             // the caller takes what it can from the text
    }
    return out;
}

Text words_of(std::initializer_list<Text> words) {
    std::vector<Text> out(words);
    std::erase_if(out, [](const Text& w) { return w.empty(); });
    return join(out, U" ");
}

Text between_tags(TextView text, TextView name) {
    const Text open = U"<" + Text(name) + U">", close = U"</" + Text(name) + U">";
    const std::size_t a = text.find(open);
    const std::size_t b = a == text.npos ? a : text.find(close, a);
    return b == text.npos ? Text() : Text(text.substr(a + open.size(), b - a - open.size()));
}

void read_fb2(std::string_view data, Info& info) {
    if (data.find("<body") == data.npos && xml_text(data).find(U"<body") == Text::npos) throw BookError("no text found");
    const Head head = fb2_head(data);
    if (!head.xml) {        // broken: at least the title and the author, like the reader does
        info.title = clean(unescape_html(replace_tags(between_tags(head.text, U"book-title"), U"")));
        const Text author = clean(unescape_html(replace_tags(between_tags(head.text, U"author"), U" ")));
        if (!author.empty()) info.authors.push_back(author);
        return;
    }
    const Element* description = child(&head.xml->root(), U"description");
    const Element* about = child(description, U"title-info");
    const Element* paper = child(description, U"publish-info");
    info.title = plain(child(about, U"book-title"));
    for (const Element* a : children(about, U"author")) {
        const Text first = plain(child(a, U"first-name")), middle = plain(child(a, U"middle-name")),
                   last = plain(child(a, U"last-name")), nick = plain(child(a, U"nickname"));
        const Text name = words_of({first, middle, last});
        if (name.empty() && nick.empty()) continue;
        info.authors.push_back(name.empty() ? nick : name);
        info.sort.push_back(name.empty() ? nick : words_of({last, first, middle}));
    }
    for (const Element* g : children(about, U"genre")) {
        const Text code = plain(g), low = lower(code);
        if (!low.empty() && low != U"unrecognised" && low != U"other") info.genres.push_back(genre_name(code));
    }
    info.lang = plain(child(about, U"lang"));
    if (const Element* annotation = child(about, U"annotation")) {
        std::vector<Text> lines;
        for (const Element* p : annotation->children) {
            Text line = plain(p);
            if (!line.empty()) lines.push_back(std::move(line));
        }
        info.annotation = lines.empty() ? plain(annotation) : join(lines, U"\n");
    }
    for (const Element* source : {about, paper}) {
        const Element* series = child(source, U"sequence");
        if (!series || series->get_or(U"name").empty() || !info.series.empty()) continue;
        info.series = series->get_or(U"name");
        info.number = series->get_or(U"number");
    }
    info.publisher = plain(child(paper, U"publisher"));
    info.isbn = plain(child(paper, U"isbn"));
    const Element* date = child(about, U"date");
    info.year = year_of(plain(child(paper, U"year")));
    if (info.year.empty() && date) info.year = year_of(date->get_or(U"value"));
    if (info.year.empty()) info.year = year_of(plain(date));
}

// Everything that is not a digit of base64 is skipped.
std::string from_base64(std::string_view text) {
    static constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    unsigned bits = 0;
    int have = 0;
    for (const char c : text) {
        const std::size_t value = digits.find(c);
        if (value == digits.npos) continue;
        bits = (bits << 6 | static_cast<unsigned>(value)) & 0xFFFFFF;
        have += 6;
        if (have >= 8) {
            have -= 8;
            out += static_cast<char>(bits >> have & 0xFF);
        }
    }
    return out;
}

// The contents of <binary id="...">.
std::string_view fb2_binary(std::string_view data, const std::string& id) {
    static constexpr std::string_view tag = "<binary", space = " \t\r\n\f\v";
    for (std::size_t at = data.find(tag); at != data.npos; at = data.find(tag, at + 1)) {
        const std::size_t close = data.find('>', at);
        if (close == data.npos) break;
        const std::string_view head = data.substr(at, close - at);
        for (std::size_t i = head.find("id"); i != head.npos; i = head.find("id", i + 1)) {
            if (space.find(head[i - 1]) == space.npos) continue;
            std::size_t j = std::min(head.find_first_not_of(space, i + 2), head.size());
            if (j == head.size() || head[j] != '=') continue;
            j = std::min(head.find_first_not_of(space, j + 1), head.size());
            if (j == head.size() || (head[j] != '"' && head[j] != '\'')) continue;
            const std::string_view value = head.substr(j + 1);
            if (!value.starts_with(id) || value.size() == id.size()) continue;
            if (value[id.size()] != '"' && value[id.size()] != '\'') continue;
            const std::size_t end = data.find("</binary>", close);
            return end == data.npos ? std::string_view() : data.substr(close + 1, end - close - 1);
        }
    }
    return {};
}

std::string fb2_cover(std::string_view data) {
    const Head head = fb2_head(data);
    if (!head.xml) return {};
    const Element* page = child(child(child(&head.xml->root(), U"description"), U"title-info"), U"coverpage");
    if (!page) return {};
    for (const Element* image : page->children) {
        Text id = href(*image);
        id.erase(0, id.find_first_not_of(U'#'));
        if (!id.empty()) return from_base64(fb2_binary(data, to_utf8(id)));
    }
    return {};
}

// ---------------------------------------------------------------- EPUB
bool has_drm(Zip& zip) {
    static constexpr TextView path = U"META-INF/encryption.xml";
    if (!zip.has(path)) return false;
    try {
        const Xml xml(zip.read(path));
        const std::vector<Element*> all = all_elements(xml.root());
        return std::any_of(all.begin(), all.end(), [](const Element* e) {
            const TextView method = e->get_or(U"Algorithm");        // scrambled fonts are not a protection of the text
            return e->name() == U"EncryptionMethod" && method != U"http://www.idpf.org/2008/embedding" &&
                   method != U"http://ns.adobe.com/pdf/enc#RC";
        });
    } catch (const XmlError&) {
        return true;
    }
}

int rating_of(TextView text) {
    try {
        std::size_t used = 0;
        const std::string s = to_utf8(strip(text));
        const double value = std::stod(s, &used);
        if (used != s.size() || !std::isfinite(value)) return -1;
        return static_cast<int>(std::nearbyint(std::clamp(value / 2, 0.0, 5.0)));
    } catch (const std::exception&) {
        return -1;
    }
}

// Facts from an OPF package: the one inside an EPUB or a metadata.opf file.
void read_package(const Element& package, Info& info) {
    static const Regex urn("^(?:urn:)?isbn:?", "i");
    static const Regex number("^(?:97[89]" DORLI_RE_D "{10}|" DORLI_RE_D "{9}[" DORLI_RE_D "Xx])$");
    static const Regex gaps("[" DORLI_RE_S "-]");
    Element* meta = child(&package, U"metadata");
    if (!meta) return;
    const std::vector<Element*> all = all_elements(*meta);
    std::map<std::pair<Text, Text>, Text> refines;
    for (const Element* e : all) {
        TextView id = e->get_or(U"refines");
        if (e->name() != U"meta" || id.empty()) continue;
        id.remove_prefix(std::min(id.find_first_not_of(U'#'), id.size()));
        refines[{Text(id), Text(e->get_or(U"property"))}] = clean(inner_text(*e));
    }
    for (const Element* e : all) {
        const TextView tag = e->name();
        const Text raw = inner_text(*e), text = clean(raw);
        const auto value = [&](TextView name) {     // the last one with this name, in any namespace
            Text out;
            for (const auto& [key, v] : e->attributes) {
                if (local_name(key) == name) out = v;
            }
            return out;
        };
        const auto refined = [&](TextView property) {
            const auto it = refines.find({value(U"id"), Text(property)});
            return it == refines.end() ? Text() : it->second;
        };
        if (tag == U"meta") {
            const Text name = value(U"name");
            if (name == U"calibre:series") {
                info.series = value(U"content");
            } else if (name == U"calibre:series_index") {
                info.number = whole(value(U"content"));
            } else if (name == U"calibre:rating") {
                const int rating = rating_of(value(U"content"));
                if (rating >= 0) info.rating = rating;
            } else if (value(U"property") == U"belongs-to-collection" && info.series.empty()) {
                info.series = text;
                info.number = refined(U"group-position");
            }
        } else if (text.empty()) {
            continue;
        } else if (tag == U"title" && info.title.empty()) {
            info.title = text;
        } else if (tag == U"creator" && std::find(info.authors.begin(), info.authors.end(), text) == info.authors.end()) {
            Text role = value(U"role");
            if (role.empty()) role = refined(U"role");
            if (!role.empty() && role != U"aut") continue;
            Text sort = value(U"file-as");
            if (sort.empty()) sort = refined(U"file-as");
            if (sort.empty()) sort = surname_first(text);
            info.authors.push_back(text);
            info.sort.push_back(clean(replace_all(sort, U",", U" ")));
        } else if (tag == U"language" && info.lang.empty()) {
            info.lang = text;
        } else if (tag == U"publisher" && info.publisher.empty()) {
            info.publisher = text;
        } else if (tag == U"date" && info.year.empty()) {
            info.year = year_of(text);
        } else if (tag == U"subject") {
            info.genres.push_back(text);
        } else if (tag == U"description" && info.annotation.empty()) {
            info.annotation = without_html(raw);
        } else if (tag == U"identifier" && info.isbn.empty()) {
            const Text bare = urn.replace(text, U"");
            if (upper(value(U"scheme")) == U"ISBN" || number.test(gaps.replace(bare, U""))) info.isbn = bare;
        }
    }
}

std::string epub_cover(Zip& zip) {
    const auto [path, xml] = epub_package(zip);
    const std::vector<Element*> all = all_elements(xml.root());
    Text cover_id;
    for (const Element* e : all) {
        if (e->name() == U"meta" && e->get_or(U"name") == U"cover") {
            cover_id = e->get_or(U"content");
            break;
        }
    }
    int best = 0;
    Text where;
    for (const Element* e : all) {
        if (e->name() != U"item" || !e->get_or(U"media-type").starts_with(U"image/")) continue;
        const std::vector<Text> properties = split_words(e->get_or(U"properties"));
        const Text id(e->get_or(U"id")), to(e->get_or(U"href"));
        const int rank = std::find(properties.begin(), properties.end(), U"cover-image") != properties.end() ? 3
                         : !cover_id.empty() && id == cover_id                                               ? 2
                         : lower(id + to).find(U"cover") != Text::npos                                       ? 1
                                                                                                             : 0;
        if (rank > best) {
            best = rank;
            where = to;
        }
    }
    return best ? zip.read(path_normal(path_join(path_dir(path), unquote(where)))) : std::string();
}

// ---------------------------------------------------------------- DOCX, ODT
void read_office(std::string_view data, Info& info, TextView content, TextView meta) {
    Zip zip(data);
    if (!zip.has(content)) throw BookError("damaged file: no text inside");
    std::optional<Xml> xml;
    try {
        xml.emplace(std::string_view(zip.read(meta)));
    } catch (const std::runtime_error&) {       // a document may have no facts
        return;
    }
    for (const Element* e : all_elements(xml->root())) {
        const TextView tag = e->name();
        const Text text = clean(e->text);
        if (text.empty()) continue;
        if (tag == U"title") {
            info.title = text;
        } else if ((tag == U"creator" || tag == U"initial-creator") && info.authors.empty()) {
            info.authors.push_back(text);
        } else if (tag == U"description") {
            info.annotation = text;
        } else if (tag == U"language") {
            info.lang = text;
        }
    }
}

// ---------------------------------------------------------------- TXT, HTML, Markdown
void read_html(TextView text, Info& info) {
    static const Regex title("<title[^>]*>(.*?)</title>", "si");
    static const Regex lang("<html[^>]*(?<![" DORLI_RE_W "])lang[" DORLI_RE_S "]*=[" DORLI_RE_S "]*[\"']?([-" DORLI_RE_W "]+)", "i");
    static const Regex meta("<meta(?![" DORLI_RE_W "])[^>]*>", "i");
    static const Regex attribute("([-" DORLI_RE_W "]+)[" DORLI_RE_S "]*=[" DORLI_RE_S "]*([\"'])(.*?)\\2", "s");
    if (const auto m = title.search(text)) info.title = clean(unescape_html((*m)[1]));
    if (const auto m = lang.search(text)) info.lang = (*m)[1];
    for (auto m = meta.search(text); m; m = meta.search(text, m->end())) {
        std::map<Text, Text> found;
        const TextView tag = (*m)[0];
        for (auto a = attribute.search(tag); a; a = attribute.search(tag, a->end())) found[lower((*a)[1])] = (*a)[3];
        const Text name = lower(found[U"name"]), value = clean(unescape_html(found[U"content"]));
        if (name == U"author" && !value.empty()) {
            info.authors = {value};
        } else if (name == U"description") {
            info.annotation = value;
        }
    }
}

void read_markdown(TextView text, Info& info) {
    static const Regex front("---\\n(.*?)\\n(?:---|\\.\\.\\.)\\n", "s");
    static const Regex field("^(title|author|lang|language|date):[ \\t]*([^" DORLI_RE_S "].*)$", "m");
    static const Regex title("^#[" DORLI_RE_S "]+(.+?)[" DORLI_RE_S "]*#*$", "m");
    if (const auto m = front.match(text)) {
        const TextView facts = (*m)[1];
        for (auto f = field.search(facts); f; f = field.search(facts, f->end())) {
            const TextView key = (*f)[1];
            const Text value = clean(strip(strip((*f)[2]), U"\"'"));
            if (key == U"author") {
                info.authors = {value};
            } else if (key == U"title") {
                info.title = value;
            } else if (key == U"date") {
                info.year = year_of(value);
            } else {
                info.lang = value;
            }
        }
    }
    if (!info.title.empty()) return;
    if (const auto m = title.search(text)) info.title = clean(markdown_line((*m)[1]));
}

void read_gutenberg(TextView text, Info& info) {
    if (upper(text).find(U"PROJECT GUTENBERG") == Text::npos) return;
    const auto value = [&](const char* key) {
        const auto m = Regex("^" + std::string(key) + ":[" DORLI_RE_S "]*(.+)$", "m").search(text);
        return m ? std::optional(clean((*m)[1])) : std::nullopt;
    };
    if (const auto title = value("Title")) info.title = *title;
    if (const auto author = value("Author")) info.authors = {*author};
    if (const auto lang = value("Language")) info.lang = *lang;
}

void read_text(std::string_view data, const std::string& format, Info& info) {
    std::string_view head = data.substr(0, 16384);
    const bool utf16 = head.starts_with("\xFF\xFE") || head.starts_with("\xFE\xFF");
    if (!utf16 && head.find('\0') != head.npos) throw BookError("not a text file");
    if (data.find_first_not_of(" \t\n\r\f\v") == data.npos) throw BookError("no text found");
    if (utf16) head = head.substr(0, head.size() / 2 * 2);
    Text text = decode_file(head, detect_codec(data.size() <= head.size() ? head : data)).text;
    text = replace_all(replace_all(text, U"\r\n", U"\n"), U"\r", U"\n");
    if (format == "html") {
        read_html(text, info);
    } else if (format == "md") {
        read_markdown(text, info);
    } else {
        read_gutenberg(text, info);
    }
}

// Only real pictures are handed to another program.
std::optional<Picture> picture(std::string data) {
    static constexpr std::pair<std::string_view, std::string_view> kinds[] = {
        {"\xFF\xD8", "jpg"}, {"\x89PNG", "png"}, {"GIF8", "gif"}, {"BM", "bmp"}};
    for (const auto& [magic, extension] : kinds) {
        if (data.starts_with(magic)) return Picture{std::string(extension), std::move(data)};
    }
    if (data.starts_with("RIFF") && data.substr(std::min<std::size_t>(8, data.size()), 4) == "WEBP") {
        return Picture{"webp", std::move(data)};
    }
    return std::nullopt;
}

}  // namespace

std::string surname_first(std::string_view name) { return to_utf8(surname_first(TextView(from_utf8(name)))); }
std::string language(std::string_view code) { return to_utf8(language(TextView(from_utf8(code)))); }
std::string genre_name(std::string_view code) { return to_utf8(genre_name(TextView(from_utf8(code)))); }

std::string format_of(std::string_view name) {
    const Text low = lower(from_utf8(name));
    const std::size_t dot = low.rfind(U'.');
    const std::string ext = dot == low.npos ? "" : to_utf8(TextView(low).substr(dot + 1));
    static constexpr std::pair<std::string_view, std::string_view> same[] = {
        {"text", "txt"}, {"markdown", "md"}, {"htm", "html"}, {"xhtml", "html"},
        {"djv", "djvu"},  {"prc", "mobi"},    {"azw", "mobi"}};
    for (const auto& [other, format] : same) {
        if (ext == other) return std::string(format);
    }
    return ext;
}

bool is_external(std::string_view format) {
    static constexpr std::string_view formats[] = {"pdf", "mobi", "azw3", "djvu", "cbz", "cbr", "chm", "rtf", "doc"};
    return std::find(std::begin(formats), std::end(formats), format) != std::end(formats);
}

BookInfo info_from_name(std::string_view name) { return in_utf8(guess(from_utf8(name))); }

BookInfo read_info(std::string_view name, std::string_view data) {
    const std::string format = format_of(name);
    Info info;
    try {
        if (format == "fb2") {
            read_fb2(data, info);
        } else if (format == "epub") {
            Zip zip(data);
            read_package(epub_package(zip).second.root(), info);
            info.drm = has_drm(zip);
        } else if (format == "docx") {
            read_office(data, info, U"word/document.xml", U"docProps/core.xml");
        } else if (format == "odt") {
            read_office(data, info, U"content.xml", U"meta.xml");
        } else if (format == "mobi" || format == "azw3") {
            read_mobi(data, info);
        } else if (format == "pdf") {
            read_pdf(data, info);
        } else if (is_external(format)) {
            const auto magic = std::find_if(std::begin(magics), std::end(magics), [&](const auto& m) { return m.first == format; });
            if (magic != std::end(magics) && !data.starts_with(magic->second)) throw BookError("the contents do not match the file type");
            if (format == "rtf") read_rtf(data, info);
        } else {
            read_text(data, format, info);
        }
    } catch (const BookError&) {
        throw;
    } catch (const std::runtime_error& e) {         // ZipError, XmlError
        throw BookError(std::string("damaged file: ") + e.what());
    } catch (const std::out_of_range& e) {
        throw BookError(std::string("damaged file: ") + e.what());
    }
    tidy(info);
    if (info.title.empty()) {
        const Info other = guess(from_utf8(name));
        info.title = other.title;
        if (info.authors.empty()) {
            info.authors = info.sort = other.authors;       // file names mostly start with the surname
            if (info.series.empty()) {
                info.series = other.series;
                info.number = other.number;
            }
        }
    }
    BookInfo out = in_utf8(info);
    out.format = format;
    return out;
}

Path sidecar_path(const Path& book) {
    Path own = book;
    own.replace_extension();
    if (lower(from_utf8(utf8_of(own.extension()))) == U".fb2") own.replace_extension();
    own += ".opf";
    for (const Path& p : {own, book.parent_path() / "metadata.opf"}) {
        std::error_code error;
        if (std::filesystem::is_regular_file(p, error)) return p;
    }
    return {};
}

void add_sidecar(std::string_view opf, BookInfo& info) {
    Info raw;
    try {
        const Xml xml(opf);
        read_package(xml.root(), raw);
    } catch (const XmlError&) {
        return;
    }
    tidy(raw);
    if (raw.series.empty()) raw.number.clear();
    BookInfo more = in_utf8(raw);
    if (!more.genres.empty()) {
        info.tags = std::move(more.genres);
        info.genres.clear();                // the tags of calibre were made from them
    }
    if (!more.authors.empty()) {
        info.authors = std::move(more.authors);
        info.sort = std::move(more.sort);
    }
    for (std::string BookInfo::*field : {&BookInfo::title, &BookInfo::series, &BookInfo::number, &BookInfo::year,
                                         &BookInfo::lang, &BookInfo::publisher, &BookInfo::isbn, &BookInfo::annotation}) {
        if (!(more.*field).empty()) info.*field = std::move(more.*field);
    }
    if (more.rating) info.rating = more.rating;
}

std::optional<Picture> read_cover(std::string_view name, std::string_view data) {
    const std::string format = format_of(name);
    try {
        if (format == "fb2") return picture(fb2_cover(data));
        if (format == "mobi" || format == "azw3") return picture(mobi_cover(data));
        if (format != "epub" && format != "docx" && format != "odt") return std::nullopt;
        Zip zip(data);
        if (format == "epub") return picture(epub_cover(zip));
        for (const Text& n : zip.names()) {
            const Text low = lower(n);
            if (low.starts_with(U"docprops/thumbnail.") || low.starts_with(U"thumbnails/thumbnail.")) return picture(zip.read(n));
        }
    } catch (const std::exception&) {           // a book without a cover is a book too
    }
    return std::nullopt;
}

}  // namespace dorli
