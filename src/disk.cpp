#include "disk.h"

#include <algorithm>
#include <cstdlib>

#include "json.h"
#include "unicode.h"

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace dorli {

namespace {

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
    Path::string_type out;
    for (std::size_t i = 0; i < utf8.size();) {
        const CodePoint cp = decode(utf8, i);
#ifdef _WIN32
        const char32_t c = cp.value >= surrogate_shift + 0xD800 && cp.value < surrogate_shift + 0xE000 ? cp.value - surrogate_shift
                                                                                                       : cp.value;
        if (c >= 0x10000) {
            out += static_cast<wchar_t>(0xD7C0 + (c >> 10));
            out += static_cast<wchar_t>(0xDC00 + (c & 0x3FF));
        } else {
            out += static_cast<wchar_t>(c);
        }
#else
        if (cp.value >= surrogate_shift + 0xDC80 && cp.value <= surrogate_shift + 0xDCFF) {
            out += static_cast<char>(cp.value & 0xFF);
        } else {
            out += utf8.substr(i, cp.size);         // a name from the command line can be any bytes
        }
#endif
        i += cp.size;
    }
    return Path(std::move(out));
}

std::string utf8_of(const Path& path) {
    const auto& name = path.native();
    std::string out;
#ifdef _WIN32
    for (std::size_t i = 0; i < name.size(); ++i) {
        char32_t c = name[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < name.size() && name[i + 1] >= 0xDC00 && name[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + (name[++i] - 0xDC00);
        } else if (c >= 0xD800 && c < 0xE000) {
            c += surrogate_shift;
        }
        append_utf8(out, c);
    }
#else
    for (std::size_t i = 0; i < name.size();) {
        const CodePoint cp = decode(name, i);
        for (std::size_t k = i; k < i + cp.size; ++k) {
            if (cp.valid) {
                out += name[k];
            } else {
                append_utf8(out, surrogate_shift + 0xDC00 + static_cast<unsigned char>(name[k]));
            }
        }
        i += cp.size;
    }
#endif
    return out;
}

Path full_path(const Path& path) {
    std::error_code e;
    Path out = std::filesystem::absolute(path, e);
    out = (e ? path : out).lexically_normal();
    out.make_preferred();
    return out.has_filename() || out == out.root_path() ? out : out.parent_path();
}

bool file_exists(const Path& path) {
    std::error_code e;
    return std::filesystem::exists(path, e);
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

Path home_dir() {
#ifdef _WIN32
    return environment("USERPROFILE");
#else
    return environment("HOME");
#endif
}

Path data_dir() {
    if (Path p = environment("DORLI_DATA"); !p.empty()) return std::filesystem::absolute(p);
#ifdef _WIN32
    Path base = environment("APPDATA");
    if (base.empty()) base = home_dir();
    return base / "dorlib-cpp" / "library";
#else
    Path base = environment("XDG_DATA_HOME");
    if (base.empty()) base = home_dir() / ".local" / "share";
    return base / "dorlib-cpp";
#endif
}

}  // namespace dorli
