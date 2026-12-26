#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>

#include "disk.h"

namespace dorli {

namespace {

[[noreturn]] void fail(const Path& path, int code = errno) {
    throw DiskError(std::error_code(code, std::generic_category()), path);
}

class File {
public:
    File(const Path& path, int flags) : path_(path), fd_(::open(path.c_str(), flags | O_CLOEXEC, 0666)) {
        if (fd_ < 0) fail(path);
    }
    ~File() {
        if (fd_ >= 0) ::close(fd_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    int fd() const { return fd_; }

    void sync() const {
#ifdef F_FULLFSYNC
        // fsync() of macOS leaves the data in the memory of the disk
        if (::fcntl(fd_, F_FULLFSYNC) == 0) return;
#endif
        while (::fsync(fd_) != 0) {
            if (errno != EINTR) fail(path_);
        }
    }

    void close() {
        const int fd = fd_;
        fd_ = -1;
        if (::close(fd) != 0 && errno != EINTR) fail(path_);    // a network disk can report a full disk here
    }

private:
    Path path_;
    int fd_;
};

void put(const Path& path, int flags, std::string_view data, bool durable) {
    File file(path, O_WRONLY | O_CREAT | flags);
    while (!data.empty()) {
        const ssize_t n = ::write(file.fd(), data.data(), data.size());
        if (n >= 0) {
            data.remove_prefix(static_cast<std::size_t>(n));
        } else if (errno != EINTR) {
            fail(path);
        }
    }
    if (durable) file.sync();
    file.close();
}

}  // namespace

void Disk::write(const Path& path, std::string_view data, bool durable) { put(path, O_TRUNC, data, durable); }

void Disk::append(const Path& path, std::string_view data, bool durable) { put(path, O_APPEND, data, durable); }

void Disk::replace(const Path& from, const Path& to) {
    if (std::rename(from.c_str(), to.c_str()) != 0) fail(to);
}

void Disk::sync_dir(const Path& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    // Some file systems cannot do it. The file itself is whole in any case.
    [[maybe_unused]] const int result = ::fsync(fd);
    ::close(fd);
}

void Disk::flush() { ::sync(); }

FileStamp file_stamp(const Path& path) {
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) fail(path);
#ifdef __APPLE__
    const timespec& t = st.st_mtimespec;
#else
    const timespec& t = st.st_mtim;
#endif
    return {static_cast<std::int64_t>(st.st_size), static_cast<std::int64_t>(t.tv_sec) * 1'000'000'000 + t.tv_nsec,
            S_ISREG(st.st_mode)};
}

std::string read_file(const Path& path) {
    const File file(path, O_RDONLY);
    std::string out;
    std::array<char, 65536> part;
    while (true) {
        const ssize_t n = ::read(file.fd(), part.data(), part.size());
        if (n == 0) return out;
        if (n > 0) {
            out.append(part.data(), static_cast<std::size_t>(n));
        } else if (errno != EINTR) {
            fail(path);
        }
    }
}

struct FolderLock::Impl {
    explicit Impl(const Path& path) : file(path, O_RDWR | O_CREAT) {}
    File file;
};

FolderLock::FolderLock(const Path& path) : impl_(std::make_unique<Impl>(path)) {
    if (::flock(impl_->file.fd(), LOCK_EX | LOCK_NB) == 0) return;
    // A network disk without locks is no reason not to start.
    if (errno == EWOULDBLOCK || errno == EACCES) fail(path, EAGAIN);
}

FolderLock::~FolderLock() = default;

std::vector<Path> drives() { return {}; }

}  // namespace dorli
