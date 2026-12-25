// Reading ZIP archives: books come in them, and some kinds of books are archives themselves.
#pragma once

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "text.h"

namespace dorli {

struct ZipError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// The archive unpacks into more than a book can need.
struct ZipTooLarge : ZipError {
    using ZipError::ZipError;
};

// Nothing is ever written to the disk, so names like "../../file" can do no harm.
class Zip {
public:
    static constexpr std::size_t max_unpacked = std::size_t{512} << 20;

    // data must live as long as the object. limit: bytes that all the calls of read() together may give.
    explicit Zip(std::string_view data, std::size_t limit = max_unpacked);

    const std::vector<Text>& names() const { return names_; }
    bool has(TextView name) const { return index_.contains(Text(name)); }
    // Throws ZipError if there is no such file or it is damaged.
    std::string read(TextView name);

private:
    std::string read_from(void* archive, std::size_t index);

    std::vector<std::shared_ptr<std::string>> repaired_;    // copies of a damaged archive; archives_ look into them
    std::vector<std::shared_ptr<void>> archives_;           // the same files; a damaged one is tried in all of them
    std::vector<Text> names_;
    std::map<Text, std::size_t> index_;
    std::size_t left_;
};

}  // namespace dorli
