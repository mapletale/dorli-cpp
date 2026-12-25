cmake_minimum_required(VERSION 3.22)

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

target_compile_definitions(dorli_options INTERFACE DORLI_VERSION="${PROJECT_VERSION}-dev")

add_executable(dorli-cpp src/main.cpp)
target_link_libraries(dorli-cpp PRIVATE dorli_options)
install(TARGETS dorli-cpp RUNTIME)


enable_testing()
add_test(NAME version COMMAND dorli-cpp --version)
set_tests_properties(version PROPERTIES PASS_REGULAR_EXPRESSION "dorli-cpp ${PROJECT_VERSION}")
