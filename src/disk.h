// Files, written so that a sudden end of the program, a full disk or a power failure never spoils them.
#pragma once

#include <cstdint>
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
    // More of a file that is written in parts. durable: all of it is on the medium when the call returns.
    virtual void append(const Path& path, std::string_view data, bool durable);
    virtual void replace(const Path& from, const Path& to);
    virtual void remove(const Path& path);      // no error if there is no such file
    virtual void make_dirs(const Path& path);
    // A second name for a file, or a copy where the file system knows no second names.
    virtual void link(const Path& from, const Path& to);
    // Everything written so far with durable = false is on the medium when the call returns, where the system can do it.
    virtual void flush();
    // The names of the files in a folder are on the medium when the call returns.
    virtual void sync_dir(const Path& path);
};

// Throws DiskError.
std::string read_file(const Path& path);
// The names of the files in a folder, sorted. An empty list if there is no such folder.
std::vector<Path> list_files(const Path& folder);

// The size and the time of the last change, in nanoseconds since 1970: the ones that Python gives.
struct FileStamp {
    std::int64_t size = 0, time = 0;
    bool regular = false;       // not a folder, a pipe or a device
    bool operator==(const FileStamp&) const = default;
};
// Of the file itself, not of a link to it. Throws DiskError.
FileStamp file_stamp(const Path& path);
bool file_exists(const Path& path);         // or a folder; false if the system does not tell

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

// A name of a file may be no text: any bytes in Linux, halves of characters in Windows. In UTF-8 they are kept as
// characters for private use, the same as in json.h, and path_of() gives the same file back.
Path path_of(std::string_view utf8);
std::string utf8_of(const Path& path);
// The whole path without "." and "..", and without a separator at the end.
Path full_path(const Path& path);

// A variable of the environment that holds a path; empty if there is none.
Path environment(const char* name);
Path home_dir();
// "C:\\", "D:\\"; empty in the systems without drives.
std::vector<Path> drives();

// The folder with the library: DORLI_DATA, or the usual place of the system.
Path data_dir();

}  // namespace dorli
