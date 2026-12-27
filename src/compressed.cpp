#include "compressed.h"

#include <bzlib.h>
#include <lzma.h>
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>

#include "translation.h"

namespace dorli {

namespace {

constexpr const char* damaged = to_translate("the file is damaged");
constexpr std::size_t piece = 1 << 16;

[[noreturn]] void fail() { throw CompressedError(damaged); }

void add(std::string& out, const std::string& buffer, std::size_t size, std::size_t max) {
    if (out.size() + size > max) throw CompressedError(to_translate("the file is too large"));
    out.append(buffer, 0, size);
}

// The counters of zlib and bzip2 are of 32 bits, so the data is given in parts.
constexpr std::size_t most_input = 1 << 30;

std::string from_gzip(std::string_view data, std::size_t max) {
    z_stream z{};
    if (inflateInit2(&z, 15 + 16) != Z_OK) throw std::bad_alloc();
    const std::unique_ptr<z_stream, void (*)(z_stream*)> end(&z, [](z_stream* s) { inflateEnd(s); });
    std::string out, buffer(piece, '\0');
    while (true) {
        const std::size_t given = std::min(data.size(), most_input);
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
        z.avail_in = static_cast<uInt>(given);
        z.next_out = reinterpret_cast<Bytef*>(buffer.data());
        z.avail_out = static_cast<uInt>(piece);
        const int result = inflate(&z, Z_NO_FLUSH);
        data.remove_prefix(given - z.avail_in);
        add(out, buffer, piece - z.avail_out, max);
        if (result == Z_STREAM_END) {
            if (!data.starts_with("\x1f\x8b")) return out;      // several parts may follow each other
            inflateReset(&z);
        } else if (result != Z_OK) {
            fail();
        }
    }
}

std::string from_xz(std::string_view data, std::size_t max) {
    lzma_stream s = LZMA_STREAM_INIT;
    if (lzma_stream_decoder(&s, std::uint64_t{1} << 30, LZMA_CONCATENATED) != LZMA_OK) throw std::bad_alloc();
    const std::unique_ptr<lzma_stream, void (*)(lzma_stream*)> end(&s, lzma_end);
    s.next_in = reinterpret_cast<const std::uint8_t*>(data.data());
    s.avail_in = data.size();
    std::string out, buffer(piece, '\0');
    while (true) {
        s.next_out = reinterpret_cast<std::uint8_t*>(buffer.data());
        s.avail_out = piece;
        const lzma_ret result = lzma_code(&s, LZMA_FINISH);
        add(out, buffer, piece - s.avail_out, max);
        if (result == LZMA_STREAM_END) return out;
        if (result != LZMA_OK) fail();
    }
}

std::string from_bzip2(std::string_view data, std::size_t max) {
    std::string out, buffer(piece, '\0');
    while (true) {
        bz_stream z{};
        if (BZ2_bzDecompressInit(&z, 0, 0) != BZ_OK) throw std::bad_alloc();
        const std::unique_ptr<bz_stream, void (*)(bz_stream*)> end(&z, [](bz_stream* s) { BZ2_bzDecompressEnd(s); });
        int result = BZ_OK;
        while (result != BZ_STREAM_END) {
            const std::size_t given = std::min(data.size(), most_input);
            z.next_in = const_cast<char*>(data.data());
            z.avail_in = static_cast<unsigned>(given);
            z.next_out = buffer.data();
            z.avail_out = static_cast<unsigned>(piece);
            result = BZ2_bzDecompress(&z);
            const std::size_t used = given - z.avail_in, got = piece - z.avail_out;
            data.remove_prefix(used);
            add(out, buffer, got, max);
            if (result != BZ_OK && result != BZ_STREAM_END) fail();
            if (result == BZ_OK && used == 0 && got == 0) fail();       // the end is cut off
        }
        if (!data.starts_with("BZh")) return out;
    }
}

// Digits of base 8, or a binary number for the large ones.
std::uint64_t tar_number(std::string_view field) {
    std::uint64_t out = 0;
    if (static_cast<unsigned char>(field[0]) == 0x80) {
        for (const char c : field.substr(field.size() - 8)) out = out << 8 | static_cast<unsigned char>(c);
        return out;
    }
    for (const char c : field) {
        if (c >= '0' && c <= '7') {
            out = out * 8 + static_cast<std::uint64_t>(c - '0');
        } else if (c != ' ' || out) {
            break;
        }
    }
    return out;
}

std::string_view until_zero(std::string_view text) { return text.substr(0, text.find('\0')); }

// The records of an extended header: "25 path=folder/name\n".
std::optional<std::string> pax_path(std::string_view records) {
    std::optional<std::string> out;
    while (!records.empty()) {
        std::size_t size = 0, i = 0;
        while (i < records.size() && i < 9 && records[i] >= '0' && records[i] <= '9') size = size * 10 + static_cast<std::size_t>(records[i++] - '0');
        if (size <= i + 1 || size > records.size()) break;
        const std::string_view record = records.substr(i + 1, size - i - 2);
        if (record.starts_with("path=")) out = record.substr(5);
        records.remove_prefix(size);
    }
    return out;
}

}  // namespace

std::string decompressed(std::string data, std::size_t max) {
    if (data.starts_with("\x1f\x8b")) return from_gzip(data, max);
    if (data.starts_with(std::string_view("\xfd""7zXZ\0", 6))) return from_xz(data, max);
    if (data.starts_with("BZh")) return from_bzip2(data, max);
    return data;
}

std::vector<TarFile> tar_files(std::string_view data) {
    constexpr std::size_t block = 512;
    std::vector<TarFile> out;
    std::optional<std::string> long_name;
    while (data.size() >= block) {
        const std::string_view head = data.substr(0, block);
        if (head.find_first_not_of('\0') == head.npos) break;
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < block; ++i) sum += i >= 148 && i < 156 ? 32U : static_cast<unsigned char>(head[i]);
        if (sum != tar_number(head.substr(148, 8))) fail();
        const std::uint64_t size = tar_number(head.substr(124, 12));
        data.remove_prefix(block);
        if (size > data.size()) fail();
        const std::string_view body = data.substr(0, size);
        const char type = head[156];
        if (type == 'L') {                          // GNU: the name of the next file
            long_name = until_zero(body);
        } else if (type == 'x') {
            if (auto path = pax_path(body)) long_name = std::move(path);
        } else {
            std::string name(until_zero(head.substr(0, 100)));
            const std::string_view prefix = until_zero(head.substr(345, 155));
            if (head.substr(257, 6) == std::string_view("ustar\0", 6) && !prefix.empty()) name = std::string(prefix) + "/" + name;
            if (long_name) name = std::move(*long_name);
            long_name.reset();
            if ((type == '0' || type == '\0' || type == '7') && !name.ends_with('/')) out.push_back({std::move(name), body});
        }
        data.remove_prefix(std::min<std::uint64_t>(data.size(), (size + block - 1) / block * block));
    }
    if (out.empty()) fail();
    return out;
}

}  // namespace dorli
