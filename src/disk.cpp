#include "disk.h"

#include <algorithm>
#include <cstdlib>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace dorli {

namespace {

Path environment(const char* name) {
#ifdef _WIN32
    const std::string narrow(name);
    const std::wstring wide(narrow.begin(), narrow.end());
    wchar_t* value = nullptr;
    std::size_t size = 0;
    if (_wdupenv_s(&value, &size, wide.c_str()) != 0 || value == nullptr) return {};
    Path out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    return value ? Path(value) : Path();
#endif
}

int process_id() {
#ifdef _WIN32
    return _getpid();
#else
    return static_cast<int>(::getpid());
#endif
}

}  // namespace

DiskError::DiskError(std::error_code code, const Path& path) : std::system_error(code, utf8_of(path)) {}

Path path_of(std::string_view utf8) {
#ifdef _WIN32
    return Path(std::u8string(utf8.begin(), utf8.end()));
#else
    return Path(std::string(utf8));         // any bytes can be a name there
#endif
}

std::string utf8_of(const Path& path) {
#ifdef _WIN32
    const std::u8string s = path.u8string();
    return std::string(s.begin(), s.end());
#else
    return path.string();
#endif
}

void Disk::make_dirs(const Path& path) {
    std::error_code e;
    std::filesystem::create_directories(path, e);
    if (e) throw DiskError(e, path);
}

void Disk::remove(const Path& path) {
    std::error_code e;
    std::filesystem::remove(path, e);
    if (e) throw DiskError(e, path);
}

void Disk::link(const Path& from, const Path& to) {
    std::error_code e;
    std::filesystem::create_hard_link(from, to, e);
    if (!e) return;
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, e);
    if (e) throw DiskError(e, to);
}

std::vector<Path> list_files(const Path& folder) {
    std::vector<Path> out;
    std::error_code e;
    for (std::filesystem::directory_iterator i(folder, e), end; !e && i != end; i.increment(e)) {
        std::error_code ignored;
        if (i->is_regular_file(ignored)) out.push_back(i->path().filename());
    }
    if (e && e != std::errc::no_such_file_or_directory) throw DiskError(e, folder);
    std::sort(out.begin(), out.end());
    return out;
}

void write_atomic(Disk& disk, const Path& path, std::string_view data, bool durable) {
    disk.make_dirs(path.parent_path());
    Path temporary = path;
    temporary += "." + std::to_string(process_id()) + ".tmp";
    try {
        disk.write(temporary, data, durable);
        disk.replace(temporary, path);
    } catch (const DiskError&) {
        try {
            disk.remove(temporary);
        } catch (const DiskError&) {        // the first error is the one to tell
        }
        throw;
    }
    if (durable) disk.sync_dir(path.parent_path());
}

bool is_leftover(const Path& path) { return path.extension() == ".tmp"; }

Path data_dir() {
    if (Path p = environment("DORLI_DATA"); !p.empty()) return std::filesystem::absolute(p);
#ifdef _WIN32
    Path base = environment("APPDATA");
    if (base.empty()) base = environment("USERPROFILE");
    return base / "dorlib-cpp" / "library";
#else
    Path base = environment("XDG_DATA_HOME");
    if (base.empty()) base = environment("HOME") / ".local" / "share";
    return base / "dorlib-cpp";
#endif
}

}  // namespace dorli
