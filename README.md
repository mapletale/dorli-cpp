# dorli-cpp

A book library and reader for the terminal: the C++ version of
[Dornix Library](https://github.com/mapletale/dornix-library). Linux, macOS and Windows.

It is at the beginning: there is no window with the library and no reader yet. The first version will have both, with
highlights and comments, all of it offline. The cards of the books have the same format as those of Dornix Library.

The library itself is ready and works from the command line:

```sh
dorli-cpp --scan ~/Books                                    # finds books in folders and ZIP archives
dorli-cpp --find "author:tolstoy year:1860..1870"           # words, "phrases", -not, OR, (brackets), tag:none, rating:>=4
```

FB2, FB2.ZIP, EPUB, DOCX, ODT, HTML, Markdown and TXT are read. The files of books are never changed: a card is found
by the contents of the file, so files can be moved and renamed. The next scan reads only what is new.

Typing can be tried in your terminal:

```sh
dorli-cpp --input-test text.txt
```

The window shows every key as the program understands it. F2 saves the text into the file, Esc leaves.
Until it is saved, the text is also kept as a draft: if the terminal is closed or the program is killed, the next start
with the same file offers it back.

The data is in `~/.local/share/dorlib-cpp` on Linux and macOS and in `%APPDATA%\dorlib-cpp\library` on Windows, or in
the folder named by `DORLI_DATA`. It is apart from the data of Dornix Library.

## Building

You need CMake 3.22, a compiler with C++20 (GCC 11, Clang 14, Xcode 14, Visual Studio 2022) and
[vcpkg](https://vcpkg.io), which gets the libraries:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

On Debian and Ubuntu it can be built without vcpkg:

```sh
sudo apt install cmake ninja-build g++ pkg-config libutf8proc-dev nlohmann-json3-dev catch2 \
  libexpat1-dev libzip-dev libpcre2-dev libsqlite3-dev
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

Python is needed only for the tests. For the checks of memory add `-DDORLI_SANITIZE=address,undefined`.

Notes point at characters of a book, so the text of a book has to be the same as in Dornix Library, to the character.
The comparison reads the same books with both programs and shows every difference. It makes random books itself or
takes files. The other one keeps the same folders with both programs: files come, change, move and go away, cards are
edited, and the cards, the list and the search have to stay the same.

```sh
python tests/compare/compare.py --reference ../dornix-library --dump build/book_dump --count 10000
python tests/compare/compare.py --reference ../dornix-library --dump build/book_dump ~/Books/*.fb2
python tests/compare/library.py --reference ../dornix-library --dump build/library_dump --count 200
```

The fuzzer looks for files that make the readers crash or hang. It needs Clang:

```sh
cmake -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DDORLI_FUZZ=ON -DDORLI_SANITIZE=address,undefined
cmake --build build-fuzz
python tests/fuzz/seeds.py seeds && mkdir -p found && build-fuzz/fuzz_books -max_total_time=300 found seeds
```

## License

MIT, see [LICENSE](LICENSE). The libraries are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
