#include "archive.h"

#include <zip.h>
#include <zlib.h>

#include <optional>

#include "encodings.h"
#include "times.h"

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

// ---------------------------------------------------------------- writing
namespace {

constexpr std::uint64_t max32 = 0xFFFFFFFF, max16 = 0xFFFF;

template <typename T>
void add_number(std::string& to, T n) {
    for (std::size_t i = 0; i < sizeof(T); ++i) to += static_cast<char>(static_cast<std::uint64_t>(n) >> (8 * i) & 0xFF);
}
void add16(std::string& to, std::uint64_t n) { add_number(to, static_cast<std::uint16_t>(std::min(n, max16))); }
void add32(std::string& to, std::uint64_t n) { add_number(to, static_cast<std::uint32_t>(std::min(n, max32))); }

// The time as ZIP keeps it, in two seconds.
std::uint32_t zip_time() {
    const std::string now = utc_now();          // 2026-01-02T03:04:05Z
    const auto part = [&](std::size_t from, std::size_t size) { return static_cast<std::uint32_t>(std::stoul(now.substr(from, size))); };
    return (part(0, 4) - 1980) << 25 | part(5, 2) << 21 | part(8, 2) << 16 | part(11, 2) << 11 | part(14, 2) << 5 | part(17, 2) / 2;
}

std::string deflated(std::string_view data) {
    z_stream z{};
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) throw ZipError("deflate");
    std::string out(deflateBound(&z, static_cast<uLong>(data.size())), '\0');
    z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    z.avail_in = static_cast<uInt>(data.size());
    z.next_out = reinterpret_cast<Bytef*>(out.data());
    z.avail_out = static_cast<uInt>(out.size());
    const int result = deflate(&z, Z_FINISH);
    out.resize(z.total_out);
    deflateEnd(&z);
    if (result != Z_STREAM_END) throw ZipError("deflate");
    return out;
}

}  // namespace

ZipWriter::ZipWriter(std::function<void(std::string_view)> out) : out_(std::move(out)), time_(zip_time()) {}

void ZipWriter::put(std::string_view bytes) {
    out_(bytes);
    at_ += bytes.size();
}

namespace {

// Does packing make it smaller? Large files are often packed inside, as a PDF is, and packing them again only takes time.
bool can_be_packed(std::string_view data) {
    constexpr std::size_t large = 1 << 20, sample = 32 << 10, count = 8;
    if (data.size() < large) return true;
    std::string samples;
    for (std::size_t n = 0; n < count; ++n) samples += data.substr((data.size() - sample) / (count - 1) * n, sample);
    return deflated(samples).size() < samples.size() / 100 * 95;
}

}  // namespace

void ZipWriter::add(std::string_view name, std::string_view data, bool pack) {
    // Then every size fits into 32 bits, and only the places in the archive may need 64.
    if (data.size() > Zip::max_unpacked || name.size() > max16) throw ZipTooLarge("the file is too large");
    pack = pack && can_be_packed(data);
    std::string packed = pack ? deflated(data) : std::string();
    if (packed.size() >= data.size()) pack = false;
    const std::string_view body = pack ? std::string_view(packed) : data;
    const std::uint64_t place = at_;
    const bool far = place >= max32;

    std::string about;                          // the same in both headers
    add16(about, 0x0800);                       // the name is in UTF-8
    add16(about, pack ? 8 : 0);
    add32(about, time_);
    add32(about, crc32(0, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size())));
    add32(about, body.size());
    add32(about, data.size());
    add16(about, name.size());

    std::string head = "PK\3\4";
    add16(head, 20);
    head += about;
    add16(head, 0);
    head += name;
    put(head);
    put(body);

    table_ += "PK\1\2";
    add16(table_, far ? 45 : 20);
    add16(table_, far ? 45 : 20);
    table_ += about;
    add16(table_, far ? 12 : 0);
    table_.append(10, '\0');                     // no comment, the first disk, no attributes
    add32(table_, place);
    table_ += name;
    if (far) {
        add16(table_, 1);
        add16(table_, 8);
        add_number(table_, place);
    }
    ++count_;
}

void ZipWriter::finish() {
    const std::uint64_t place = at_, size = table_.size();
    put(table_);
    std::string end;
    if (count_ >= max16 || place >= max32 || size >= max32) {
        const std::uint64_t large = at_;
        end += "PK\6\6";
        add_number(end, std::uint64_t{44});
        add16(end, 45);
        add16(end, 45);
        add32(end, 0);
        add32(end, 0);
        for (const std::uint64_t n : {count_, count_, size, place}) add_number(end, n);
        end += "PK\6\7";
        add32(end, 0);
        add_number(end, large);
        add32(end, 1);
    }
    end += "PK\5\6";
    add32(end, 0);
    add16(end, count_);
    add16(end, count_);
    add32(end, size);
    add32(end, place);
    add16(end, 0);
    put(end);
}

std::string make_zip(const std::vector<ZipFile>& files) {
    std::string out;
    ZipWriter zip([&](std::string_view bytes) { out += bytes; });
    for (const ZipFile& f : files) zip.add(f.name, f.data);
    zip.finish();
    return out;
}

}  // namespace dorli
