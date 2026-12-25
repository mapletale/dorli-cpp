#include "archive.h"

#include <zip.h>

#include <optional>

#include "encodings.h"

namespace dorli {

namespace {

std::string message(zip_error_t* e) {
    std::string out = zip_error_strerror(e);
    zip_error_fini(e);
    return out;
}

constexpr const char* empty_file = "the file is empty";     // for libzip it is an archive without files

// Throws ZipError. make gives a source of libzip.
template <class Make>
std::shared_ptr<void> open_source(Make make) {
    zip_error_t error;
    zip_error_init(&error);
    zip_source_t* source = make(&error);
    if (!source) throw ZipError(message(&error));
    zip_t* archive = zip_open_from_source(source, ZIP_RDONLY, &error);
    if (!archive) {
        zip_source_free(source);
        throw ZipError(message(&error));
    }
    zip_error_fini(&error);
    return std::shared_ptr<void>(archive, [](void* a) { zip_discard(static_cast<zip_t*>(a)); });
}

std::shared_ptr<void> open_archive(std::string_view data) {
    return open_source([&](zip_error_t* e) { return zip_source_buffer_create(data.data(), data.size(), 0, e); });
}

std::shared_ptr<void> open_file(const Path& path) {
    return open_source([&](zip_error_t* e) {
#ifdef _WIN32
        return zip_source_win32w_create(path.c_str(), 0, 0, e);
#else
        return zip_source_file_create(path.c_str(), 0, 0, e);
#endif
    });
}

// The archive with a new end, made by its list of files. Nothing if there is no list. If bytes were lost or added in
// the middle, the files before that place are where the list says, and the files after it are not: with move, they
// are moved there.
std::optional<std::string> repaired(std::string_view data, bool move) {
    static constexpr std::string_view end_sign("PK\5\6"), item_sign("PK\1\2");
    static constexpr std::size_t end_size = 22, item_size = 46;
    const auto number = [&](std::size_t at, std::size_t bytes) {
        std::size_t n = 0;
        while (bytes-- > 0) n = n << 8 | static_cast<unsigned char>(data[at + bytes]);
        return n;
    };
    const std::size_t end = data.rfind(end_sign);
    if (end == data.npos || end + end_size > data.size()) return std::nullopt;
    const std::size_t size = number(end + 12, 4), told = number(end + 16, 4);
    if (size > end || !data.substr(end - size).starts_with(item_sign)) return std::nullopt;
    const std::size_t start = end - size;
    std::size_t at = start, count = 0;
    while (at + item_size <= end && data.substr(at).starts_with(item_sign)) {
        at += item_size + number(at + 28, 2) + number(at + 30, 2) + number(at + 32, 2);
        ++count;
    }
    if (at > end || count > 0xFFFE) return std::nullopt;
    std::string out;
    if (!move) {
        out = data.substr(0, at);
    } else if (told > start) {
        if (told - start > data.size()) return std::nullopt;
        out.assign(told - start, '\0');
        out.append(data.substr(0, at));
    } else {
        out = data.substr(start - told, at - (start - told));
    }
    out += end_sign;
    out.append(4, '\0');
    const auto put = [&](std::size_t n, int bytes) {
        for (; bytes > 0; --bytes, n >>= 8) out += static_cast<char>(n & 0xFF);
    };
    put(count, 2);
    put(count, 2);
    put(at - start, 4);
    put(move ? told : start, 4);
    put(0, 2);
    return out;
}

}  // namespace

Zip::Zip(std::string_view data, std::size_t limit) : left_(limit) { open(data); }

Zip::Zip(OnDisk file) : left_(max_unpacked) {
    const Path& path = file.path;
    const FileStamp stamp = file_stamp(path);       // the reason why it cannot be read is better from here
    if (stamp.size == 0) throw ZipError(empty_file);
    try {
        archives_.push_back(open_file(path));
    } catch (const ZipError&) {
        if (stamp.size > static_cast<std::int64_t>(max_unpacked)) throw;
        whole_ = read_file(path);
        open(whole_);
        return;
    }
    list();
}

void Zip::open(std::string_view data) {
    if (data.empty()) throw ZipError(empty_file);
    try {
        archives_.push_back(open_archive(data));
    } catch (const ZipError&) {         // some of the files may still be whole
        for (const bool move : {false, true}) {
            auto again = repaired(data, move);
            if (!again) continue;
            const auto& copy = repaired_.emplace_back(std::make_shared<std::string>(std::move(*again)));
            try {
                archives_.push_back(open_archive(*copy));
            } catch (const ZipError&) {
            }
        }
        if (archives_.empty()) throw;
    }
    list();
}

void Zip::list() {
    auto* archive = static_cast<zip_t*>(archives_[0].get());
    const zip_int64_t count = zip_get_num_entries(archive, 0);
    for (zip_int64_t i = 0; i < count; ++i) {
        const char* name = zip_get_name(archive, static_cast<zip_uint64_t>(i), ZIP_FL_ENC_GUESS);
        if (!name) continue;
        names_.push_back(from_utf8(name));
        index_[names_.back()] = static_cast<std::size_t>(i);      // the last one with the same name counts
    }
}

std::vector<Zip::Item> Zip::items() const {
    auto* archive = static_cast<zip_t*>(archives_[0].get());
    std::vector<Item> out;
    const auto count = static_cast<zip_uint64_t>(zip_get_num_entries(archive, 0));
    for (zip_uint64_t i = 0; i < count; ++i) {
        const char* raw = zip_get_name(archive, i, ZIP_FL_ENC_RAW);
        if (!raw) continue;
        const std::string name = is_utf8(raw) ? raw : to_utf8(decode_text(raw, "cp866", OnError::replace));
        const char* strict = zip_get_name(archive, i, ZIP_FL_ENC_STRICT);
        zip_stat_t stat;
        zip_stat_init(&stat);
        const bool sized = zip_stat_index(archive, i, 0, &stat) == 0 && (stat.valid & ZIP_STAT_SIZE);
        out.push_back({static_cast<std::size_t>(i), strict ? strict : name, name, sized ? stat.size : 0});
    }
    return out;
}

std::string Zip::read(TextView name) {
    const auto it = index_.find(Text(name));
    if (it == index_.end()) throw ZipError("There is no item named '" + to_utf8(name) + "' in the archive");
    return read_index(it->second);
}

std::string Zip::read_item(const Item& item, std::size_t limit) {
    left_ = limit;
    if (item.size > limit) throw ZipTooLarge("the archive unpacks into too much data");
    return read_index(item.index);
}

std::string Zip::read_index(std::size_t index) {
    for (std::size_t i = 0;; ++i) {
        try {
            return read_from(archives_[i].get(), index);
        } catch (const ZipTooLarge&) {
            throw;
        } catch (const ZipError&) {
            if (i + 1 == archives_.size()) throw;
        }
    }
}

std::string Zip::read_from(void* opened, std::size_t index) {
    auto* archive = static_cast<zip_t*>(opened);
    const std::unique_ptr<zip_file_t, decltype(&zip_fclose)> file(zip_fopen_index(archive, index, 0), zip_fclose);
    if (!file) throw ZipError(zip_strerror(archive));
    // The size that the archive tells may be false, so memory is taken only for what really comes out.
    std::string out;
    char part[1 << 16];
    for (;;) {
        const zip_int64_t n = zip_fread(file.get(), part, sizeof part);
        if (n < 0) throw ZipError(zip_file_strerror(file.get()));
        if (n == 0) break;
        if (static_cast<std::size_t>(n) > left_) throw ZipTooLarge("the archive unpacks into too much data");
        left_ -= static_cast<std::size_t>(n);
        out.append(part, static_cast<std::size_t>(n));
    }
    return out;
}

std::string make_zip(const std::vector<ZipFile>& files, const std::function<void(double)>& progress) {
    zip_error_t error;
    zip_error_init(&error);
    const std::unique_ptr<zip_source_t, decltype(&zip_source_free)> out(zip_source_buffer_create(nullptr, 0, 0, &error), zip_source_free);
    if (!out) throw ZipError(message(&error));
    zip_source_keep(out.get());
    std::unique_ptr<zip_t, decltype(&zip_discard)> archive(zip_open_from_source(out.get(), ZIP_TRUNCATE, &error), zip_discard);
    if (!archive) {
        zip_source_free(out.get());
        throw ZipError(message(&error));
    }
    zip_error_fini(&error);
    for (const ZipFile& f : files) {
        zip_source_t* data = zip_source_buffer(archive.get(), f.data.data(), f.data.size(), 0);
        if (!data || zip_file_add(archive.get(), f.name.c_str(), data, ZIP_FL_ENC_UTF_8) < 0) {
            zip_source_free(data);
            throw ZipError(zip_strerror(archive.get()));
        }
    }
    if (progress) {
        const auto tell = [](zip_t*, double part, void* to) { (*static_cast<const std::function<void(double)>*>(to))(part); };
        zip_register_progress_callback_with_state(archive.get(), 0.02, tell, nullptr,
                                                  const_cast<std::function<void(double)>*>(&progress));
    }
    if (zip_close(archive.get()) != 0) throw ZipError(zip_strerror(archive.get()));
    static_cast<void>(archive.release());
    zip_stat_t stat;
    zip_stat_init(&stat);
    const auto failed = [&] { return ZipError(zip_error_strerror(zip_source_error(out.get()))); };
    if (zip_source_stat(out.get(), &stat) != 0 || zip_source_open(out.get()) != 0) throw failed();
    std::string whole(static_cast<std::size_t>(stat.size), '\0');
    std::size_t at = 0;
    while (at < whole.size()) {
        const zip_int64_t n = zip_source_read(out.get(), whole.data() + at, whole.size() - at);
        if (n <= 0) break;
        at += static_cast<std::size_t>(n);
    }
    zip_source_close(out.get());
    if (at != whole.size()) throw failed();
    return whole;
}

}  // namespace dorli
