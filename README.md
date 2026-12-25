# dorli-cpp

A book library and reader for the terminal: the C++ version of
[Dornix Library](https://github.com/mapletale/dornix-library). Linux, macOS and Windows.

It is at the beginning: there is no library and no reader yet. The first version will scan folders, keep a card for
every book, search, read books and keep highlights and comments, all of it offline. The cards will have the same format
as those of Dornix Library.

## Building

You need CMake 3.22, a compiler with C++20 (GCC 11, Clang 14, Xcode 14, Visual Studio 2022).
[vcpkg](https://vcpkg.io) will bring the libraries:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

The tests: `ctest --test-dir build --output-on-failure`.

## License

MIT, see [LICENSE](LICENSE).
