# dorli-cpp

A book library and reader for the terminal: the C++ version of
[Dornix Library](https://github.com/mapletale/dornix-library). Linux, macOS and Windows.

It is at the beginning: there is no library and no reader yet. The first version will scan folders, keep a card for
every book, search, read books and keep highlights and comments, all of it offline. The cards will have the same format
as those of Dornix Library.

What works now is the ground for typing text. Try it in your terminal:

```sh
dorli-cpp --input-test text.txt
```

The window shows every key as the program understands it. F2 saves the text into the file, Esc leaves.

## Building

You need CMake 3.22, a compiler with C++20 (GCC 11, Clang 14, Xcode 14, Visual Studio 2022) and
[vcpkg](https://vcpkg.io), which gets the libraries:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

On Debian and Ubuntu it can be built without vcpkg:

```sh
sudo apt install cmake ninja-build g++ pkg-config libutf8proc-dev catch2
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

(`catch2` must be version 3; with an older one add `-DDORLI_TESTS=OFF`.)

## Tests

```sh
ctest --test-dir build --output-on-failure                  # parts of the program
pip install -r tests/terminal/requirements.txt
DORLI=build/dorli-cpp python -m pytest tests/terminal       # the program in a real terminal
```

Python is needed only for the second kind of tests. For the checks of memory add
`-DDORLI_SANITIZE=address,undefined`.

## License

MIT, see [LICENSE](LICENSE). The libraries are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
