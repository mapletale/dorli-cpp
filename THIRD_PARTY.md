# Libraries

| Library | What for | License |
| --- | --- | --- |
| [Expat](https://github.com/libexpat/libexpat) | XML inside books | MIT |
| [libzip](https://libzip.org) | ZIP archives | BSD-3-Clause |
| [libcurl](https://curl.se) | the internet; macOS has its own | curl (MIT-like) |
| [OpenSSL](https://www.openssl.org) | safe connections, only in Linux | Apache-2.0 |
| [XZ Utils](https://tukaani.org/xz/) (liblzma) | dictionaries in `.xz` | 0BSD |
| [bzip2](https://sourceware.org/bzip2/) | dictionaries in `.bz2` | bzip2-1.0.6 |
| [zlib](https://zlib.net) | compressed parts of PDF; used by libzip | Zlib |
| [PCRE2](https://github.com/PCRE2Project/pcre2) | regular expressions | BSD-3-Clause with an exception |
| [nlohmann/json](https://github.com/nlohmann/json) | cards in JSON | MIT |
| [SQLite](https://sqlite.org) | the index of the library | public domain |
| [utf8proc](https://github.com/JuliaLang/utf8proc) | characters, their width and kind | MIT, and the Unicode data license |

`src/html_parser.cpp` follows `html/parser.py` of [Python](https://www.python.org) 3.13, and the tables in
`src/entities.inc` and `src/codepages.inc` are made from the tables of Python (PSF License 2,
© Python Software Foundation). The readers of the book formats follow
[Dornix Library](https://github.com/mapletale/dornix-library) (MIT).

Only for the tests, not a part of the program: [Catch2](https://github.com/catchorg/Catch2) (BSL-1.0),
[pytest](https://pytest.org) (MIT), [pyte](https://github.com/selectel/pyte) (LGPL-3.0),
[pywinpty](https://github.com/andfoy/pywinpty) (MIT).
