// ZIP archives: books come in them, some kinds of books are archives themselves, and a backup is one.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "disk.h"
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

    // Reads from the disk, so the size of the archive does not matter. Throws DiskError too. A damaged archive that is
    // not too large is read as well as it can be.
    struct OnDisk {
        const Path& path;
    };
    explicit Zip(OnDisk file);

    // Every file, also those with the same name.
    struct Item {
        std::size_t index;
        std::string member;     // its name by the rules of ZIP, as in the cards of Dornix Library
        std::string name;       // for people: archives often hold names in UTF-8 or CP866 and do not say so
        std::uint64_t size;     // as the archive tells
    };
    std::vector<Item> items() const;
    // The limit is for every call here. Throws ZipError.
    std::string read_item(const Item& item, std::size_t limit = max_unpacked);

    const std::vector<Text>& names() const { return names_; }
    bool has(TextView name) const { return index_.contains(Text(name)); }
    // Throws ZipError if there is no such file or it is damaged.
    std::string read(TextView name);

private:
    void open(std::string_view data);
    void list();
    std::string read_index(std::size_t index);
    std::string read_from(void* archive, std::size_t index);

    std::string whole_;         // a damaged archive from the disk
    std::vector<std::shared_ptr<std::string>> repaired_;    // copies of a damaged archive; archives_ look into them
    std::vector<std::shared_ptr<void>> archives_;           // the same files; a damaged one is tried in all of them
    std::vector<Text> names_;
    std::map<Text, std::size_t> index_;
    std::size_t left_;
};

// Writes a new archive piece by piece, so it can be larger than the memory.
class ZipWriter {
public:
    // out: takes the bytes of the archive in their order.
    explicit ZipWriter(std::function<void(std::string_view)> out);
    // name: UTF-8. pack: false for contents that are compressed already. Throws ZipError.
    void add(std::string_view name, std::string_view data, bool pack = true);
    // The table of the files. The archive is not one until this is written.
    void finish();

private:
    void put(std::string_view bytes);

    std::function<void(std::string_view)> out_;
    std::string table_;
    std::uint64_t at_ = 0, count_ = 0;
    std::uint32_t time_;
};

struct ZipFile {
    std::string name, data;
};
// A new archive with these files, in memory. Throws ZipError.
std::string make_zip(const std::vector<ZipFile>& files);

}  // namespace dorli
