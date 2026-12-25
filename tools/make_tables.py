"""Writes src/entities.inc, src/codepages.inc and src/genres.inc from the tables of Python and of Dornix Library.

Run it by hand when they change:  python tools/make_tables.py path/to/dornix-library
"""

import encodings.aliases
import html.entities
import pathlib
import re
import sys

SRC = pathlib.Path(__file__).resolve().parent.parent / "src"
NOTE = "// Made by tools/make_tables.py, do not edit.\n"

PAGES = """cp1251 koi8_r cp866 cp1252 iso8859_5 latin_1 koi8_u koi8_t kz1048 ptcp154 cp1250 cp1253 cp1254 cp1255 cp1256
cp1257 cp1258 cp1125 cp437 cp737 cp775 cp850 cp852 cp855 cp857 cp858 cp860 cp861 cp862 cp863 cp865 cp869 cp874
iso8859_2 iso8859_3 iso8859_4 iso8859_6 iso8859_7 iso8859_8 iso8859_9 iso8859_10 iso8859_11 iso8859_13 iso8859_14
iso8859_15 iso8859_16 mac_cyrillic mac_roman mac_greek mac_latin2 mac_turkish""".split()


def quoted(text):
    return '"%s"' % re.sub(r'(["\\])', r"\\\1", text)


def write(name, lines):
    (SRC / name).write_text(NOTE + "\n".join(lines) + "\n", encoding="ascii", newline="\n")


def entities():
    out = []
    for name, value in sorted(html.entities.html5.items()):
        points = [ord(c) for c in value] + [0]
        out.append("{%s, 0x%X, 0x%X}," % (quoted(name), points[0], points[1]))
    write("entities.inc", out)


def codepages():
    out = []
    for page in PAGES:
        points = []
        for byte in range(128, 256):
            try:
                points.append(ord(bytes([byte]).decode(page)))
            except UnicodeDecodeError:
                points.append(0)
        names = sorted({page, page.replace("_", "")} | {a for a, codec in encodings.aliases.aliases.items() if codec == page})
        rows = [", ".join("0x%04X" % p for p in points[i:i + 16]) for i in range(0, 128, 16)]
        out.append('{"%s", " %s ", {\n    %s}},' % (page, " ".join(names), ",\n    ".join(rows)))
    write("codepages.inc", out)


def genres(reference):
    sys.path.insert(0, reference)
    from dorlib.genres import NAMES
    write("genres.inc", ["{%s, %s}," % (quoted(code), quoted(name)) for code, name in sorted(NAMES.items())])


if __name__ == "__main__":
    entities()
    codepages()
    genres(sys.argv[1])
