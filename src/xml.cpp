#include "xml.h"

#include <expat.h>

#include <algorithm>
#include <memory>

#include "encodings.h"

namespace dorli {

namespace {

constexpr std::size_t max_depth = 800;      // the readers go down the tree by recursion

bool is_ascii_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

// The encoding that <?xml ... encoding="..."?> tells.
std::string declared(std::string_view data) {
    data = data.substr(0, 200);
    const auto skip = [&](std::size_t i) {
        while (i < data.size() && is_ascii_space(data[i])) ++i;
        return i;
    };
    std::size_t at = skip(0);
    if (data.substr(at).starts_with("\xEF\xBB\xBF")) at += 3;
    if (!data.substr(at).starts_with("<?xml")) return {};
    const std::size_t stop = std::min(data.find('>', at), data.size());
    static constexpr std::string_view word = "encoding";
    for (at = data.find(word, at); at != data.npos && at < stop; at = data.find(word, at + 1)) {
        std::size_t i = skip(at + word.size());
        if (i >= data.size() || data[i] != '=') continue;
        i = skip(i + 1);
        if (i >= data.size() || (data[i] != '"' && data[i] != '\'')) continue;
        const std::size_t end = std::min(
            data.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.:-", ++i), data.size());
        if (end > i && end < data.size() && (data[end] == '"' || data[end] == '\'')) return codec_name(data.substr(i, end - i));
    }
    return {};
}

// Fixes what careless book makers leave: HTML entities (&nbsp;), unknown entities and bare ampersands in links.
Text repaired(TextView text) {
    static constexpr TextView own[] = {U"amp", U"lt", U"gt", U"quot", U"apos"};
    const auto known = [](TextView name) { return std::find(std::begin(own), std::end(own), name) != std::end(own); };
    const auto number = [](TextView name) {
        if (!name.starts_with(U'#')) return false;
        name.remove_prefix(1);
        const bool hex = name.starts_with(U'x');
        if (hex) name.remove_prefix(1);
        return !name.empty() && std::all_of(name.begin(), name.end(), [&](char32_t c) {
            const char32_t low = ascii_lower(c);
            return hex ? (c >= U'0' && c <= U'9') || (low >= U'a' && low <= U'f') : is_digit(c);
        });
    };
    Text out;
    for (std::size_t i = 0;;) {
        const std::size_t at = text.find(U'&', i);
        out += text.substr(i, at == text.npos ? text.npos : at - i);
        if (at == text.npos) return out;
        std::size_t end = at + 1;
        if (end < text.size() && text[end] == U'#') ++end;
        const std::size_t first = end;
        while (end < text.size() && is_word_char(text[end])) ++end;
        i = at + 1;
        if (end == first || end == text.size() || text[end] != U';') {
            out += U"&amp;";
            continue;
        }
        const TextView name = text.substr(at + 1, end - at - 1);
        if (known(name) || number(name)) {
            out += U'&';
            continue;
        }
        if (name.starts_with(U'#')) {
            out += U"&amp;";
            continue;
        }
        const Text value = unescape_html(text.substr(at, end + 1 - at));
        i = end + 1;
        if (value.starts_with(U'&')) continue;
        for (const char32_t c : value) {
            if (c == U'<') {
                out += U"&lt;";
            } else if (c == U'>') {
                out += U"&gt;";
            } else {
                out += c;
            }
        }
    }
}

// A name with a namespace comes from Expat as "namespace}name".
Text full_name(const XML_Char* name) {
    Text out = from_utf8(name);
    if (out.find(U'}') != out.npos) out.insert(out.begin(), U'{');
    return out;
}

struct Builder {
    XML_Parser parser;
    std::deque<Element>& elements;
    Element* root = nullptr;
    std::vector<Element*> open{};
    Element* last = nullptr;        // closed last; the text goes after it
    std::string data{};
    std::string error{};

    void flush() {
        if (data.empty()) return;
        if (last) {
            last->tail += from_utf8(data);
        } else if (!open.empty()) {
            open.back()->text += from_utf8(data);
        }
        data.clear();
    }

    void stop(std::string why) {
        error = std::move(why);
        XML_StopParser(parser, XML_FALSE);
    }

    static void XMLCALL start(void* self, const XML_Char* name, const XML_Char** attributes) {
        auto& b = *static_cast<Builder*>(self);
        b.flush();
        if (b.open.size() >= max_depth) return b.stop("elements are nested too deep");
        Element& e = b.elements.emplace_back();
        e.tag = full_name(name);
        for (; *attributes; attributes += 2) e.attributes.emplace_back(full_name(attributes[0]), from_utf8(attributes[1]));
        if (b.open.empty()) {
            b.root = &e;
        } else {
            b.open.back()->children.push_back(&e);
        }
        b.open.push_back(&e);
        b.last = nullptr;
    }

    static void XMLCALL end(void* self, const XML_Char*) {
        auto& b = *static_cast<Builder*>(self);
        b.flush();
        b.last = b.open.back();
        b.open.pop_back();
    }

    static void XMLCALL characters(void* self, const XML_Char* s, int n) {
        static_cast<Builder*>(self)->data.append(s, static_cast<std::size_t>(n));
    }

    // Expat gives an unknown entity here if the file names an outer DTD.
    static void XMLCALL other(void* self, const XML_Char* s, int n) {
        if (n >= 2 && s[0] == '&') {
            static_cast<Builder*>(self)->stop("undefined entity " + std::string(s, static_cast<std::size_t>(n)));
        }
    }
};

}  // namespace

TextView local_name(TextView tag) {
    const std::size_t at = tag.rfind(U'}');
    return at == tag.npos ? tag : tag.substr(at + 1);
}

TextView Element::name() const { return local_name(tag); }

std::optional<TextView> Element::get(TextView attribute) const {
    for (const auto& [key, value] : attributes) {
        if (key == attribute) return value;
    }
    return std::nullopt;
}

Xml::Xml(TextView text) {
    try {
        parse(text);
    } catch (const XmlError&) {
        parse(repaired(text));
    }
}

Xml::Xml(std::string_view bytes) : Xml(TextView(xml_text(bytes))) {}

void Xml::parse(TextView text) {
    elements_.clear();
    // Bytes that could not be read are no reason to refuse the whole book.
    Text readable(text);
    for (char32_t& c : readable) {
        if (c >= 0xD800 && c < 0xE000) c = U'\uFFFD';
    }
    const std::string bytes = to_utf8(readable);
    const std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> parser(XML_ParserCreateNS("utf-8", '}'),
                                                                              XML_ParserFree);
    if (!parser) throw std::bad_alloc();
    Builder b{parser.get(), elements_};
    XML_SetUserData(parser.get(), &b);
    XML_SetElementHandler(parser.get(), Builder::start, Builder::end);
    XML_SetCharacterDataHandler(parser.get(), Builder::characters);
    XML_SetDefaultHandlerExpand(parser.get(), Builder::other);
    constexpr std::size_t piece = std::size_t{1} << 24;
    for (std::size_t at = 0;; at += piece) {
        const std::string_view part = std::string_view(bytes).substr(at, piece);
        const bool final = at + part.size() == bytes.size();
        if (XML_Parse(parser.get(), part.data(), static_cast<int>(part.size()), final) != XML_STATUS_OK) {
            const std::string why = !b.error.empty() ? b.error : XML_ErrorString(XML_GetErrorCode(parser.get()));
            throw XmlError(why + ": line " + std::to_string(XML_GetCurrentLineNumber(parser.get())));
        }
        if (final) break;
    }
    root_ = b.root;
}

Text xml_text(std::string_view bytes) {
    std::string codec = declared(bytes);
    // Whoever says UTF-16 in letters of one byte is wrong.
    if (codec.empty() || codec.starts_with("utf-16")) codec = "utf-8";
    // Files that say windows-1251 but are really UTF-8 are common.
    if (is_utf8(bytes)) codec = "utf-8";
    Text text;
    try {
        text = decode_text(bytes, codec, OnError::fail);
    } catch (const DecodeError&) {
        text = decode_file(bytes).text;
    }
    TextView rest = text;
    while (rest.starts_with(U'\uFEFF')) rest.remove_prefix(1);
    const TextView line = lstrip(rest);
    if (line.starts_with(U"<?xml")) {
        const std::size_t end = line.find(U'>');
        if (end != line.npos && end >= 6 && line[end - 1] == U'?') rest = line.substr(end + 1);
    }
    return Text(rest);
}

Element* child(const Element* e, TextView name) {
    if (!e) return nullptr;
    for (Element* c : e->children) {
        if (c->name() == name) return c;
    }
    return nullptr;
}

std::vector<Element*> children(const Element* e, TextView name) {
    std::vector<Element*> out;
    if (!e) return out;
    for (Element* c : e->children) {
        if (c->name() == name) out.push_back(c);
    }
    return out;
}

std::vector<Element*> all_elements(Element& e) {
    std::vector<Element*> out, todo{&e};
    while (!todo.empty()) {
        Element* next = todo.back();
        todo.pop_back();
        out.push_back(next);
        todo.insert(todo.end(), next->children.rbegin(), next->children.rend());
    }
    return out;
}

namespace {

void add_inner(const Element& e, Text& out) {
    out += e.text;
    for (const Element* c : e.children) {
        add_inner(*c, out);
        out += c->tail;
    }
}

}  // namespace

Text inner_text(const Element& e) {
    Text out;
    add_inner(e, out);
    return out;
}

}  // namespace dorli
