// XML as a tree, parsed by Expat like in Python, so that both programs find the same files broken.
#pragma once

#include <deque>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "text.h"

namespace dorli {

struct Element {
    Text tag;               // "{namespace}name"
    std::vector<std::pair<Text, Text>> attributes;
    Text text;              // before the first child
    Text tail;              // after the element, up to the next one
    std::vector<Element*> children;

    TextView name() const;                              // without the namespace
    std::optional<TextView> get(TextView attribute) const;
    TextView get_or(TextView attribute, TextView other = {}) const { return get(attribute).value_or(other); }
};

// The name without the namespace.
TextView local_name(TextView tag);

struct XmlError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Xml {
public:
    // Throws XmlError. Entities of HTML and bare ampersands are put right.
    explicit Xml(TextView text);
    explicit Xml(std::string_view bytes);
    Xml(Xml&&) = default;
    Xml& operator=(Xml&&) = default;

    Element& root() const { return *root_; }

private:
    void parse(TextView text);

    std::deque<Element> elements_;
    Element* root_ = nullptr;
};

// The text of an XML file, without a byte order mark and the <?xml ...?> line.
Text xml_text(std::string_view bytes);

// The first child with this name (without a namespace), or nullptr; e may be nullptr too.
Element* child(const Element* e, TextView name);
std::vector<Element*> children(const Element* e, TextView name);
// The element and everything inside it, in the order of the file.
std::vector<Element*> all_elements(Element& e);
// All the text inside.
Text inner_text(const Element& e);

}  // namespace dorli
