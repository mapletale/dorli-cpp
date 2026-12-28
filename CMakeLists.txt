cmake_minimum_required(VERSION 3.22)

option(DORLI_TESTS "Build the unit tests" ON)
if(DORLI_TESTS)
  list(APPEND VCPKG_MANIFEST_FEATURES "tests")
endif()

project(dorli-cpp VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(DORLI_SANITIZE "" CACHE STRING "Sanitizers for GCC and Clang, for example address,undefined")
# One file without libraries beside it, if vcpkg gives static libraries.
if(MSVC AND VCPKG_TARGET_TRIPLET MATCHES "-static$")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(DORLI_FUZZ "Build the fuzzer of the book formats; needs Clang" OFF)
option(DORLI_WERROR "Treat warnings as errors" OFF)
option(DORLI_RELEASE "A program to give away: without -dev in its version, and it needs only the system" OFF)

# utf8proc has a CMake package in vcpkg and only a pkg-config file in Linux distributions.
find_package(unofficial-utf8proc CONFIG QUIET)
if(TARGET utf8proc)
  set(DORLI_UTF8PROC utf8proc)
else()
  find_package(utf8proc CONFIG QUIET)
  if(TARGET utf8proc::utf8proc)
    set(DORLI_UTF8PROC utf8proc::utf8proc)
  else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(UTF8PROC REQUIRED IMPORTED_TARGET libutf8proc)
    set(DORLI_UTF8PROC PkgConfig::UTF8PROC)
  endif()
endif()

find_package(nlohmann_json 3.11 CONFIG REQUIRED)
find_package(BZip2 REQUIRED)
find_package(CURL REQUIRED)
find_package(EXPAT REQUIRED)
find_package(Threads REQUIRED)
find_package(LibLZMA REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(ZLIB REQUIRED)

# vcpkg has CMake packages for libzip and PCRE2; those of Linux distributions are not always whole.
if(DEFINED VCPKG_TARGET_TRIPLET)
  find_package(libzip CONFIG REQUIRED)
  find_package(PCRE2 CONFIG REQUIRED COMPONENTS 32BIT)
  set(DORLI_ZIP libzip::zip)
  set(DORLI_PCRE2 PCRE2::32BIT)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBZIP REQUIRED IMPORTED_TARGET libzip)
  pkg_check_modules(PCRE2 REQUIRED IMPORTED_TARGET libpcre2-32)
  set(DORLI_ZIP PkgConfig::LIBZIP)
  set(DORLI_PCRE2 PkgConfig::PCRE2)
endif()

add_library(dorli_options INTERFACE)
if(MSVC)
  target_compile_options(dorli_options INTERFACE /W4 /utf-8 /permissive-)
  target_compile_definitions(dorli_options INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  if(DORLI_WERROR)
    target_compile_options(dorli_options INTERFACE /WX)
  endif()
else()
  target_compile_options(dorli_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
  if(DORLI_WERROR)
    target_compile_options(dorli_options INTERFACE -Werror)
  endif()
  if(DORLI_SANITIZE)
    target_compile_options(dorli_options INTERFACE -fsanitize=${DORLI_SANITIZE} -fno-sanitize-recover=all
                                                   -fno-omit-frame-pointer)
    target_link_options(dorli_options INTERFACE -fsanitize=${DORLI_SANITIZE})
  endif()
endif()

add_library(dorli_core STATIC
  src/ai.cpp
  src/ai_windows.cpp
  src/app.cpp
  src/app_commands.cpp
  src/archive.cpp
  src/assessment.cpp
  src/book_epub.cpp
  src/book_fb2.cpp
  src/book_html.cpp
  src/book_markdown.cpp
  src/book_office.cpp
  src/book_text.cpp
  src/backup.cpp
  src/bookfolder.cpp
  src/bookinfo.cpp
  src/books.cpp
  src/card_window.cpp
  src/cards.cpp
  src/disk.cpp
  src/compressed.cpp
  src/dictionaries.cpp
  src/dlbook.cpp
  src/drafts.cpp
  src/editor.cpp
  src/encodings.cpp
  src/help.cpp
  src/html_parser.cpp
  src/info_mobi.cpp
  src/info_pdf.cpp
  src/info_rtf.cpp
  src/input.cpp
  src/input_windows.cpp
  src/json.cpp
  src/keeping.cpp
  src/keeping_books.cpp
  src/layout.cpp
  src/library.cpp
  src/loose_json.cpp
  src/net.cpp
  src/notes.cpp
  src/notes_list.cpp
  src/online.cpp
  src/pages.cpp
  src/panels.cpp
  src/parsing.cpp
  src/reader.cpp
  src/reader_cursor.cpp
  src/reading.cpp
  src/regex.cpp
  src/scan.cpp
  src/screen.cpp
  src/search.cpp
  src/settings.cpp
  src/sha256.cpp
  src/sha512.cpp
  src/sources.cpp
  src/sqlite.cpp
  src/text.cpp
  src/themes.cpp
  src/times.cpp
  src/translate.cpp
  src/translation.cpp
  src/ui.cpp
  src/ui_files.cpp
  src/unicode.cpp
  src/wordforms.cpp
  src/xml.cpp
  $<IF:$<PLATFORM_ID:Windows>,src/desktop_windows.cpp,src/desktop_posix.cpp>
  $<IF:$<PLATFORM_ID:Windows>,src/disk_windows.cpp,src/disk_posix.cpp>
  $<IF:$<PLATFORM_ID:Windows>,src/terminal_windows.cpp,src/terminal_posix.cpp>)
target_include_directories(dorli_core PUBLIC src)
target_compile_definitions(dorli_core PUBLIC DORLI_VERSION="${PROJECT_VERSION}$<$<NOT:$<BOOL:${DORLI_RELEASE}>>:-dev>")
target_link_libraries(dorli_core PUBLIC dorli_options nlohmann_json::nlohmann_json
                      PUBLIC Threads::Threads PRIVATE BZip2::BZip2 CURL::libcurl EXPAT::EXPAT LibLZMA::LibLZMA SQLite::SQLite3 ZLIB::ZLIB ${DORLI_PCRE2} ${DORLI_UTF8PROC} ${DORLI_ZIP})

add_executable(dorli src/main.cpp src/commands.cpp src/input_test.cpp)
target_link_libraries(dorli PRIVATE dorli_core)
if(DORLI_RELEASE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(dorli PRIVATE -static-libstdc++ -static-libgcc)
endif()
install(TARGETS dorli RUNTIME)

if(DORLI_TESTS)
  enable_testing()
  find_package(Catch2 3 CONFIG REQUIRED)
  add_executable(unit_tests
    tests/unit/test_ai.cpp
    tests/unit/test_app.cpp
    tests/unit/test_backup.cpp
    tests/unit/test_bookfolder.cpp
    tests/unit/test_books.cpp
    tests/unit/test_cards.cpp
    tests/unit/test_dictionaries.cpp
    tests/unit/test_dlbook.cpp
    tests/unit/test_drafts.cpp
    tests/unit/test_editor.cpp
    tests/unit/test_input.cpp
    tests/unit/test_input_windows.cpp
    tests/unit/test_json.cpp
    tests/unit/test_library.cpp
    tests/unit/test_online.cpp
    tests/unit/test_pages.cpp
    tests/unit/test_reader.cpp
    tests/unit/test_scan.cpp
    tests/unit/test_screen.cpp
    tests/unit/test_search.cpp
    tests/unit/test_unicode.cpp
    tests/unit/test_walk.cpp)
  target_link_libraries(unit_tests PRIVATE dorli_core Catch2::Catch2WithMain ${DORLI_ZIP})
  target_compile_definitions(unit_tests PRIVATE DORLI_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME unit COMMAND unit_tests)
  add_executable(book_dump tools/book_dump.cpp)
  target_link_libraries(book_dump PRIVATE dorli_core)
  add_executable(notes_dump tools/notes_dump.cpp)
  target_link_libraries(notes_dump PRIVATE dorli_core)
  add_executable(library_dump tools/library_dump.cpp)
  target_link_libraries(library_dump PRIVATE dorli_core)
  add_executable(online_dump tools/online_dump.cpp)
  target_link_libraries(online_dump PRIVATE dorli_core)
endif()

if(DORLI_FUZZ)
  target_compile_options(dorli_core PRIVATE -fsanitize=fuzzer-no-link)
  foreach(name fuzz_books fuzz_data)
    add_executable(${name} tests/fuzz/${name}.cpp)
    target_link_libraries(${name} PRIVATE dorli_core)
    target_compile_options(${name} PRIVATE -fsanitize=fuzzer)
    target_link_options(${name} PRIVATE -fsanitize=fuzzer)
  endforeach()
endif()
