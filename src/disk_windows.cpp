#include <windows.h>

#include <algorithm>
#include <array>

#include "disk.h"

namespace dorli {

namespace {

[[noreturn]] void fail(const Path& path, DWORD code) {
    throw DiskError(std::error_code(static_cast<int>(code), std::system_category()), path);
}

// Longer names than 260 characters need a prefix.
std::wstring native(const Path& path) {
    std::wstring name = path.native();
    if (name.size() < 240) return name;
    name = std::filesystem::absolute(path).make_preferred().native();
    if (name.starts_with(L"\\\\?\\")) return name;
    if (name.starts_with(L"\\\\")) return L"\\\\?\\UNC" + name.substr(1);
    return L"\\\\?\\" + name;
}

// An antivirus or a synchronizing program can hold a file for a moment.
template <typename Call>
bool patiently(Call call) {
    for (const DWORD pause : {50, 100, 200, 400, 0}) {
        if (call()) return true;
        const DWORD e = GetLastError();
        if (pause == 0 || (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION)) return false;
        Sleep(pause);
    }
    return false;
}

class File {
public:
    File(const Path& path, DWORD access, DWORD share, DWORD creation) : path_(path) {
        const std::wstring name = native(path);
        const bool opened = patiently([&] {
            handle_ = CreateFileW(name.c_str(), access, share, nullptr, creation, FILE_ATTRIBUTE_NORMAL, nullptr);
            return handle_ != INVALID_HANDLE_VALUE;
        });
        if (!opened) fail(path, GetLastError());
    }
    ~File() {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    HANDLE handle() const { return handle_; }

private:
    Path path_;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

void put(const File& file, const Path& path, std::string_view data, bool durable) {
    while (!data.empty()) {
        DWORD n = 0;
        const DWORD part = static_cast<DWORD>(std::min<std::size_t>(data.size(), 1 << 20));
        if (!WriteFile(file.handle(), data.data(), part, &n, nullptr)) fail(path, GetLastError());
        data.remove_prefix(n);
    }
    if (durable && !FlushFileBuffers(file.handle())) fail(path, GetLastError());
}

}  // namespace

void Disk::write(const Path& path, std::string_view data, bool durable) {
    put(File(path, GENERIC_WRITE, 0, CREATE_ALWAYS), path, data, durable);
}

void Disk::append(const Path& path, std::string_view data, bool durable) {
    // FlushFileBuffers() needs more than the right to append
    const File file(path, GENERIC_WRITE, 0, OPEN_ALWAYS);
    if (!SetFilePointerEx(file.handle(), {}, nullptr, FILE_END)) fail(path, GetLastError());
    put(file, path, data, durable);
}

void Disk::replace(const Path& from, const Path& to) {
    const std::wstring a = native(from), b = native(to);
    if (!patiently([&] {
            return MoveFileExW(a.c_str(), b.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        })) {
        fail(to, GetLastError());
    }
}

void Disk::sync_dir(const Path&) {}         // MOVEFILE_WRITE_THROUGH has done it

void Disk::flush() {}                       // only an administrator may flush a whole volume

FileStamp file_stamp(const Path& path) {
    // Asked from the open file: the folder can have older facts. A file in a cloud is not brought from there for it.
    const std::wstring name = native(path);
    const HANDLE file = CreateFileW(name.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) fail(path, GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};
    const bool known = GetFileInformationByHandle(file, &info) != 0;
    const DWORD error = GetLastError();
    const bool on_disk = GetFileType(file) == FILE_TYPE_DISK;
    CloseHandle(file);
    if (!known) fail(path, error);
    const auto whole = [](DWORD high, DWORD low) { return static_cast<std::int64_t>(std::uint64_t{high} << 32 | low); };
    // 100 nanoseconds since 1601
    const std::int64_t time = whole(info.ftLastWriteTime.dwHighDateTime, info.ftLastWriteTime.dwLowDateTime);
    return {whole(info.nFileSizeHigh, info.nFileSizeLow), (time - 116'444'736'000'000'000) * 100,
            on_disk && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)};
}

std::string read_file(const Path& path) {
    const File file(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING);
    std::string out;
    std::array<char, 65536> part;
    while (true) {
        DWORD n = 0;
        if (!ReadFile(file.handle(), part.data(), static_cast<DWORD>(part.size()), &n, nullptr)) {
            fail(path, GetLastError());
        }
        if (n == 0) return out;
        out.append(part.data(), n);
    }
}

struct FolderLock::Impl {
    explicit Impl(const Path& path)
        : file(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, OPEN_ALWAYS) {}
    File file;
};

FolderLock::FolderLock(const Path& path) : impl_(std::make_unique<Impl>(path)) {
    OVERLAPPED at{};            // the first byte, as msvcrt.locking() of Python does
    if (LockFileEx(impl_->file.handle(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at)) return;
    const DWORD e = GetLastError();
    if (e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING) {
        throw DiskError(std::make_error_code(std::errc::resource_unavailable_try_again), path);
    }
}

FolderLock::~FolderLock() = default;

std::vector<Path> drives() {
    std::vector<Path> out;
    const DWORD bits = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (bits & (1U << i)) out.emplace_back(std::wstring{static_cast<wchar_t>(L'A' + i), L':', L'\\'});
    }
    return out;
}

}  // namespace dorli
