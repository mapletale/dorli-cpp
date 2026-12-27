// Files compressed with gzip, xz or bzip2, and tar archives: dictionaries come in them.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dorli {

// The text is shown to the user.
struct CompressedError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// The contents, whichever of the three it is, or the data itself if it is none of them. Throws CompressedError if it is
// damaged or gives more than max bytes.
std::string decompressed(std::string data, std::size_t max);

struct TarFile {
    std::string name;
    std::string_view data;
};
// The files of an archive that is not compressed; folders, links and devices are left out. They look into data.
std::vector<TarFile> tar_files(std::string_view data);

}  // namespace dorli
