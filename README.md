# dorli-cpp

A book library and reader for the terminal: the C++ version of
[Dornix Library](https://github.com/mapletale/dornix-library). Linux, macOS and Windows.

Books are found in folders, listed, searched, tagged and read, with highlights, comments and bookmarks. All of it works
offline; the internet is used only by the commands that need it. The cards of the books have the same format as those of
Dornix Library.

```sh
dorli                                                       # the library
dorli ~/Books                                               # the same, after a scan of the folder
```

Type to filter the list: words, `"phrases"`, `author:tolstoy`, `year:1860..1870`, `-not`, `OR`, `(brackets)`,
`tag:none`, `rating:>=4`. The most used keys:

| Key | What it does |
| --- | --- |
| Enter | read the book from the place where you stopped; F9 the last books |
| F1 | help, F10 the menu |
| F2, F3 | scan folders, add one book |
| F4 | the card: every field can be changed, `F` shows the books with the same value |
| F5, F6, F7 | sorting, status, rating |
| F8 | remove from the library; the file stays, and the book can be restored |
| Ins, Ctrl+A | mark books: the card, status, rating and tags then change in all of them |
| Ctrl+T, Ctrl+L | tags, virtual libraries |
| Ctrl+D | facts about the book from the internet |
| Ctrl+P, Ctrl+V | a request for an AI chat goes to the clipboard, its answer comes back to the card |
| Ctrl+N | notes of the book; List, Notes of all the books |
| Tab | to the panels at the sides of the list |
| Alt+X | exit |

In a book:

| Key | What it does |
| --- | --- |
| Right, Left, PgDn, PgUp | turn the pages |
| Tab, G, / | contents, go to a page or a percent, search |
| F, U | footnotes and links of the page, back to the place before a jump |
| Enter | a cursor; Shift and the arrows select |
| 1 to 6, C | highlight in a color, comment |
| T | translate the word at the cursor or the selected text; without a cursor, any word |
| B, L | bookmark, the list of notes; there F2 saves them as Markdown |
| J, + and -, 1, 2, 0 | justified lines, width of the page, one or two pages |

The mouse works too. The interface is in English, Russian and French, and letter commands work in the Russian layout.

What you type is safe: every text is kept as a draft while it is typed. If the terminal is closed or the
program is killed, the text is offered back at the next start and waits in Library, Unsaved texts. If it cannot be
saved, for example because the disk is full, the window stays open with the text.

The same without the windows:

```sh
dorli --scan ~/Books                                        # finds books in folders and ZIP archives
dorli --find "author:tolstoy year:1860..1870"
```

## Backup, and moving from Dornix Library

```sh
dorli --backup cards.zip                                    # all the cards in one file
dorli --backup-all library.zip                              # the same with the books themselves
dorli --import ~/.local/share/dorlib                        # adds the cards of Dornix Library, or of a backup
dorli --restore cards.zip                                   # puts the backup in the place of the library
```

The same is in the menu Library. A backup has the cards with notes, tags and places in the books, and, if you want, the
books. Every file of a backup is read again and checked before the backup is called ready. Books of a backup that are not
on this computer go to the book folder; those that are here are not written again. Both programs read the backups of each
other, with the dictionaries, which go with the books. Plugins and settings in a backup of Dornix Library are left in it.
The library that cards are taken from is only read.

An import keeps what is here: other cards fill the empty fields, and notes and tags of both sides stay. It can be
repeated at any time, and then takes only what is new. A restore makes the library the same as the backup. Before both, the
present library is saved to `backups` in the folder with the data.

## Facts from the internet

Ctrl+D asks Open Library and FantLab, and Google Books if you give a free key to it, about the book or about all the
marked books. You see the old and the new value of every field and choose what to save. The title, the author and the ISBN
are sent, nothing else, and only by this command. The sources are switched on and off in the menu Library.

## Dictionaries

T in a book translates without the internet. Library, Dictionaries downloads free dictionaries of
[FreeDict](https://freedict.org) and takes your own files: StarDict, DSL of Lingvo and dictd, also in ZIP and tar
archives. A form is found by its base word in English, Russian and French: went - go, mice - mouse.

## The opinion of an AI

The program never talks to an AI itself. Ctrl+P copies a request about the book, or about up to 10 marked books; paste
it into any AI chat, copy the answer and press Ctrl+V. The score, how well known the book is, the age, what to read next
and tags are shown, and you choose what goes into the card. The request holds the facts of the book, never its text, your
tags, notes or ratings. `ai:>=8 fame:>=4` finds books by the opinion.

## Books and data

FB2, FB2.ZIP, EPUB, DOCX, ODT, HTML, Markdown and TXT are read. PDF, MOBI, AZW3, RTF, DOC, DJVU, CBZ, CBR and CHM
get a card with the facts from the file, and Enter opens them in another program.

"Pack with the notes" in the menu Book makes one `.dlbook` file with the book, its card, notes and highlights. Another
computer, with this program or with Dornix Library, takes it like any book, and joins the notes with those it has. It is
an ordinary ZIP archive.

If you agree, new books are copied into one folder, `~/Dorli Library` unless you choose another. Each copy is read back
and compared with the book. Then you can have the originals deleted: just before that the copy is compared once more, and
the card that knows it is written to the disk first. The files of a calibre library, of Dornix Library and archives with
other files in them are never deleted this way.

The files of books are never changed: a card is found by the contents of the file, so files can be moved and renamed.
The next scan reads only what is new. Facts that calibre has written to `metadata.opf` are used too.

Typing can be tried in your terminal:

```sh
dorli --input-test text.txt
```

The window shows every key as the program understands it. F2 saves the text into the file, Esc leaves.
Until it is saved, the text is also kept as a draft: if the terminal is closed or the program is killed, the next start
with the same file offers it back.

The data is in `~/.local/share/dorlib-cpp` on Linux and macOS and in `%APPDATA%\dorlib-cpp\library` on Windows, or in
the folder named by `DORLI_DATA`. It is apart from the data of Dornix Library.

## Installing

The program is one file. Take the archive for your system from
[Releases](https://github.com/mapletale/dorli-cpp/releases), unpack it and start `dorli` in a terminal. It needs
Ubuntu 22.04, Debian 12 or another Linux with glibc 2.35, macOS 13, or Windows 10 version 1809; nothing else has to be
installed.

To start it as `dorli` from any folder, put the program where the system looks for commands:

```sh
sudo mkdir -p /usr/local/bin && sudo install dorli /usr/local/bin     # Linux and macOS
copy dorli.exe %LOCALAPPDATA%\Microsoft\WindowsApps                   # Windows, cmd
```

Dornix Library has a command `dorli` too. If both are installed, the one that comes first in `PATH` starts; Dornix
Library can always be started as `dorlib`.

The program is not signed. macOS may refuse to start it until you run `xattr -d com.apple.quarantine dorli`, and
Windows may ask whether to run it. `SHA256SUMS` in the release has the checksums of the archives.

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
  libexpat1-dev libzip-dev libpcre2-dev libsqlite3-dev zlib1g-dev libcurl4-openssl-dev liblzma-dev libbz2-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

(`catch2` must be version 3; with an older one add `-DDORLI_TESTS=OFF`.)

## Tests

```sh
ctest --test-dir build --output-on-failure                  # parts of the program and its windows
python -m pytest tests/test_translations.py                 # every text is translated
pip install -r tests/terminal/requirements.txt
DORLI=build/dorli python -m pytest tests/terminal           # the program in a real terminal
```

Python is needed only for the tests. One of the unit tests walks through the whole program with random keys, a disk that fails and sites that
answer anything; `DORLI_SEEDS=2000` makes it longer. Another one, in the terminal, kills the program in the middle of anything; `DORLI_KILLS=500` makes it longer. For the checks of memory add `-DDORLI_SANITIZE=address,undefined`.

Notes point at characters of a book, so the text of a book has to be the same as in Dornix Library, to the character.
The comparison reads the same books with both programs and shows every difference. It makes random books itself or
takes files. The other one keeps the same folders with both programs: files come, change, move and go away, cards are
edited, and the cards, the list and the search have to stay the same; then each program reads a backup made by the other. The third one changes the texts of books and
looks whether both programs find the notes at the same places.

```sh
python tests/compare/compare.py --reference ../dornix-library --dump build/book_dump --count 10000
python tests/compare/compare.py --reference ../dornix-library --dump build/book_dump ~/Books/*.fb2
python tests/compare/library.py --reference ../dornix-library --dump build/library_dump --count 200
python tests/compare/notes.py --reference ../dornix-library --dump build/notes_dump --count 5000
```

The fuzzers look for books, and for dictionaries, cards, backups, answers of sites and keys, that make the program crash or
hang. They need Clang:

```sh
cmake -B build-fuzz -DCMAKE_CXX_COMPILER=clang++ -DDORLI_FUZZ=ON -DDORLI_SANITIZE=address,undefined
cmake --build build-fuzz
python tests/fuzz/seeds.py seeds && mkdir -p found && build-fuzz/fuzz_books -max_total_time=300 found seeds
python tests/fuzz/data_seeds.py data-seeds && mkdir -p data-found && build-fuzz/fuzz_data -max_total_time=300 data-found data-seeds
```

A release is made by a tag with the version of `CMakeLists.txt`, such as `v0.1.0`, and its text is in `docs/releases`. The
archives are built, started on systems where nothing is installed for them, and put into the release of the tag, or into a
draft if there is none. Every system goes on by itself, so a missing Mac does not hold the others. What only a person can
see is in [docs/manual-checks.md](docs/manual-checks.md).

## License

MIT, see [LICENSE](LICENSE). The libraries are listed in [THIRD_PARTY.md](THIRD_PARTY.md).
