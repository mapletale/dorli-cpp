"""Reads the same books with Dornix Library and with this program and shows every difference.

    python tests/compare/compare.py --reference ../dornix-library --dump build/book_dump [--count 2000] [files...]

Differences that are meant to be are in is_known(), with the reasons.
"""

import argparse
import json
import os
import pathlib
import subprocess
import sys
import tempfile

import samples


def plain(value):
    """Lone surrogates as this program keeps them, see src/json.h."""
    if isinstance(value, str):
        return "".join(chr(ord(c) + 0x100000) if "\ud800" <= c <= "\udfff" else c for c in value)
    if isinstance(value, (list, tuple)):
        return [plain(v) for v in value]
    if isinstance(value, dict):
        return {k: plain(v) for k, v in value.items()}
    return value


def by_reference(name, data):
    from dorlib import bookinfo, books
    out = {}
    try:
        b = books.load(name, data=data)
        out["book"] = {
            "title": b.title, "author": b.author, "fmt": b.fmt, "damaged": b.damaged,
            "chapters": [[c.title or "", c.blocks] for c in b.chapters],
            "links": [[ci, bi, a, z, where, None if isinstance(where, str) else books.note_text(b, where)]
                      for (ci, bi), found in sorted(b.links.items()) for a, z, where in found]}
    except books.BookError as e:
        out["book"] = {"error": str(e)}
    try:
        out["info"] = bookinfo.read(name, data)
    except books.BookError as e:
        out["info"] = {"error": str(e)}
    cover = bookinfo.cover(name, data)
    out["cover"] = cover and [cover[0], len(cover[1])]
    return plain(out)


class Program:
    def __init__(self, path):
        self.process = subprocess.Popen([path], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.file = pathlib.Path(tempfile.mkdtemp()) / "book"

    def read(self, name, data):
        self.file.write_bytes(data)
        self.process.stdin.write(("%s\t%s\n" % (plain(name), self.file)).encode("utf-8"))
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise SystemExit("the program has stopped at " + name)
        return json.loads(line)


MARKS = dict.fromkeys(list(range(0xF0000, 0xF1000)) + list(range(0x100000, 0x101000)) + [0xFFFFD])


def without_marks(book):
    """The reference leaves its inner marks in the text of a broken FB2 file that is read like HTML."""
    if book.get("fmt") != "fb2" or not any(ord(c) in MARKS for ch, blocks in book["chapters"]
                                           for text in [ch] + [t for _k, t in blocks] for c in text):
        return None
    return [[ch.translate(MARKS), [[k, t.translate(MARKS)] for k, t in blocks]] for ch, blocks in book["chapters"]]


def is_known(part, theirs, ours, whole):
    """Is it one of the differences that are meant to be? whole: everything the reference tells about the book."""
    if part == "cover":
        return theirs is None           # the reference refuses a picture with a spoiled end
    if "surrogates not allowed" in theirs.get("error", ""):
        return True                     # a few bytes that are not text: the reference refuses the whole book
    if part == "info" and "error" in ours and "error" in whole["book"]:
        return True                     # facts from a damaged archive with a book that nobody can read
    if "error" in theirs and "error" in ours:
        return True                     # both refuse the book, only the words are different
    if part == "book" and "error" not in theirs and "error" not in ours:
        if theirs["fmt"] == "md" and theirs["title"] != ours["title"]:
            # the reference leaves the marks of a footnote in the title of the book
            theirs = dict(theirs, title=theirs["title"].translate(MARKS))
            if theirs == ours:
                return True
        chapters = without_marks(theirs)
        if chapters is not None:
            return chapters == ours["chapters"] and all(theirs[k] == ours[k] for k in ("title", "author", "damaged"))
    return False


def differences(theirs, ours):
    """[(part, theirs, ours)]"""
    out = []
    for part in ("book", "info", "cover"):
        a, b = theirs[part], ours[part]
        if a != b and not is_known(part, a, b, theirs):
            out.append((part, a, b))
    return out


def show(part, a, b):
    if part == "cover" or "error" in a or "error" in b:
        return "%s\n    theirs %.300r\n    ours   %.300r" % (part, a, b)
    lines = []
    for key in a:
        if a[key] == b.get(key):
            continue
        x, y = a[key], b.get(key)
        if key == "chapters":
            x = [(i, -1, c[0]) for i, c in enumerate(x)] + [(i, k, *t) for i, c in enumerate(x) for k, t in enumerate(c[1])]
            y = [(i, -1, c[0]) for i, c in enumerate(y)] + [(i, k, *t) for i, c in enumerate(y) for k, t in enumerate(c[1])]
        if isinstance(x, list):
            x, y = [v for v in x if v not in y][:3], [v for v in y if v not in x][:3]
        lines.append("%s.%s\n    theirs %.700r\n    ours   %.700r" % (part, key, x, y))
    return "\n".join(lines)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--reference", required=True)
    p.add_argument("--dump", required=True)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--count", type=int, default=2000)
    p.add_argument("--show", type=int, default=5)
    p.add_argument("files", nargs="*")
    args = p.parse_args()
    sys.path.insert(0, args.reference)
    program = Program(args.dump)
    if args.files:
        books = ((f, os.path.basename(f), pathlib.Path(f).read_bytes(), False) for f in args.files)
    else:
        books = ((n, *samples.make(n)) for n in range(args.first, args.first + args.count))
    total = readable = different = damaged = refused = 0
    for number, name, data, bad in books:
        theirs, ours = by_reference(name, data), program.read(name, data)
        total += 1
        readable += "error" not in theirs["book"]
        found = differences(theirs, ours)
        if found and bad and name.endswith((".epub", ".docx", ".odt", ".zip")):
            # zipfile and libzip save different things from a damaged archive
            damaged += 1
            refused += "error" in ours["book"] and "error" not in theirs["book"]
        elif found:
            different += 1
            if different <= args.show:
                print("=== %s: %s" % (number, name))
                for part, a, b in found:
                    print(show(part, a, b))
    print("%d books, %d of them readable, %d with differences; damaged archives: %d read in another way, "
          "%d read only by the reference" % (total, readable, different, damaged, refused))
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
