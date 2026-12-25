cmake_minimum_required(VERSION 3.22)

option(DORLI_TESTS "Build the unit tests" ON)
if(DORLI_TESTS)
  list(APPEND VCPKG_MANIFEST_FEATURES "tests")
endif()

project(dorli-cpp VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(DORLI_SANITIZE "" CACHE STRING "Sanitizers for GCC and Clang, for example address,undefined")
# One file without libraries beside it, if vcpkg gives static libraries.
if(MSVC AND VCPKG_TARGET_TRIPLET MATCHES "-static$")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(DORLI_WERROR "Treat warnings as errors" OFF)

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
  src/cards.cpp
  src/disk.cpp
  src/drafts.cpp
  src/editor.cpp
  src/input.cpp
  src/input_windows.cpp
  src/json.cpp
  src/screen.cpp
  src/unicode.cpp
  $<IF:$<PLATFORM_ID:Windows>,src/disk_windows.cpp,src/disk_posix.cpp>
  $<IF:$<PLATFORM_ID:Windows>,src/terminal_windows.cpp,src/terminal_posix.cpp>)
target_include_directories(dorli_core PUBLIC src)
target_compile_definitions(dorli_core PUBLIC DORLI_VERSION="${PROJECT_VERSION}-dev")
target_link_libraries(dorli_core PUBLIC dorli_options nlohmann_json::nlohmann_json PRIVATE ${DORLI_UTF8PROC})

add_executable(dorli-cpp src/main.cpp src/input_test.cpp)
target_link_libraries(dorli-cpp PRIVATE dorli_core)
install(TARGETS dorli-cpp RUNTIME)

if(DORLI_TESTS)
  enable_testing()
  find_package(Catch2 3 CONFIG REQUIRED)
  add_executable(unit_tests
    tests/unit/test_cards.cpp
    tests/unit/test_drafts.cpp
    tests/unit/test_editor.cpp
    tests/unit/test_input.cpp
    tests/unit/test_input_windows.cpp
    tests/unit/test_json.cpp
    tests/unit/test_screen.cpp
    tests/unit/test_unicode.cpp)
  target_link_libraries(unit_tests PRIVATE dorli_core Catch2::Catch2WithMain)
  target_compile_definitions(unit_tests PRIVATE DORLI_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME unit COMMAND unit_tests)
endif()
