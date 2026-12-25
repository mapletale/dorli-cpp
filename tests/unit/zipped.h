#pragma once

#include <zip.h>

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

using Files = std::vector<std::pair<std::string, std::string>>;

// A ZIP archive with these files.
inline std::string zipped(const Files& files) {
    zip_error_t error;
    zip_error_init(&error);
    zip_source_t* out = zip_source_buffer_create(nullptr, 0, 0, &error);
    zip_source_keep(out);
    zip_t* archive = zip_open_from_source(out, ZIP_TRUNCATE, &error);
    for (const auto& [name, data] : files) {
        zip_source_t* file = zip_source_buffer(archive, data.data(), data.size(), 0);
        REQUIRE(zip_file_add(archive, name.c_str(), file, ZIP_FL_ENC_UTF_8) >= 0);
    }
    REQUIRE(zip_close(archive) == 0);
    REQUIRE(zip_source_open(out) == 0);
    zip_source_seek(out, 0, SEEK_END);
    std::string data(static_cast<std::size_t>(zip_source_tell(out)), '\0');
    zip_source_seek(out, 0, SEEK_SET);
    REQUIRE(zip_source_read(out, data.data(), data.size()) == static_cast<zip_int64_t>(data.size()));
    zip_source_close(out);
    zip_source_free(out);
    return data;
}
