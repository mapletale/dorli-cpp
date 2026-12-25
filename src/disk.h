// Files, written so that a sudden end of the program, a full disk or a power failure never spoils them.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace dorli {

using Path = std::filesystem::path;

class DiskError : public std::system_error {
public:
    DiskError(std::error_code code, const Path& path);
};

// Everything that changes the disk goes through here, one step a call: the tests stop the program at every step.
class Disk {
public:
    virtual ~Disk() = default;

    // A new file with these contents. durable: they are on the medium when the call returns.
    virtual void write(const Path& path, std::string_view data, bool durable);
    virtual void replace(const Path& from, const Path& to);
    virtual void remove(const Path& path);      // no error if there is no such file
    virtual void make_dirs(const Path& path);
    // A second name for a file, or a copy where the file system knows no second names.
    virtual void link(const Path& from, const Path& to);
    // The names of the files in a folder are on the medium when the call returns.
    virtual void sync_dir(const Path& path);
};

// Throws DiskError.
std::string read_file(const Path& path);
// The names of the files in a folder, sorted. An empty list if there is no such folder.
std::vector<Path> list_files(const Path& folder);

// The file has either the old contents or the new ones, whatever happens.
void write_atomic(Disk& disk, const Path& path, std::string_view data, bool durable = true);
// Is it left over by write_atomic() of a program that was stopped?
bool is_leftover(const Path& path);

// Held while the program works with a library. The system lets it go when the program ends in any way.
// Dornix Library takes the same lock, so the two programs never write to one library together.
class FolderLock {
public:
    // Throws DiskError; busy() tells whether another program has the lock.
    explicit FolderLock(const Path& file);
    ~FolderLock();
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;
    static bool busy(const DiskError& e) { return e.code() == std::errc::resource_unavailable_try_again; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Path path_of(std::string_view utf8);
std::string utf8_of(const Path& path);

// The folder with the library: DORLI_DATA, or the usual place of the system.
Path data_dir();

}  // namespace dorli
