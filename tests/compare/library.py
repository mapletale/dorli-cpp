"""Works with the same folders of books in Dornix Library and in this program: files come, change, move and go away,
cards are edited, and after every step the cards, the list, the search and the scans have to be the same. In the end each program
reads a backup made by the other one.

    python tests/compare/library.py --reference ../dornix-library --dump build/library_dump [--count 20]
"""

import argparse
import io
import json
import os
import pathlib
import random
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import samples
from compare import plain

WORDS = ["Война", "мир", "Ёлка", "елка", "The", "tale", "Солярис", "A", "Le", "l'air", "Straße", "2001", "1.5", "«Дом»",
         "İstanbul", "ΟΔΟΣ", "x,", "King", "Jr."]
TAGS = ["sf", "to read", "Классика", "классика", "ёж", "War prose", 'a "b"']
FIELDS = ["title", "author", "authors", "series", "tag", "genre", "lang", "publisher", "isbn", "format", "status", "rating",
          "year", "read", "number", "note", "file", "opened", "notes", "comment", "missing", "drm", "ai", "fame", "age", "nofield"]
ORDERS = ["author", "title", "series", "format", "percent", "status", "rating", "ai", "year", "opened"]
SHOWN = ("id title authors sort series number year format percent status rating opened missing drm search tags genres lang "
         "publisher isbn note files notes comments ai fame age").split()


class Program:
    def __init__(self, path, data):
        self.process = subprocess.Popen([path, data], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def __call__(self, do, **more):
        self.process.stdin.write(json.dumps(dict(more, do=do)).encode() + b"\n")
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise SystemExit("the program has stopped at %s %s" % (do, more))
        out = json.loads(line)
        if isinstance(out, dict) and "error" in out:
            raise SystemExit("%s %s: %s" % (do, more, out["error"]))
        return out

    def close(self):
        self.process.stdin.close()
        if self.process.wait():
            raise SystemExit("the program ended with an error")


class Reference:
    def __init__(self, data):
        from dorlib import library, scan
        self.library, self.scanner = library, scan.Scanner
        self.lib = library.Library(data)

    def scan(self, file=None, keep=None):
        s = self.scanner(self.lib)
        if file:
            s.add_file(file)
        else:
            for _p in s.run():
                pass
        changed = [[c.book, c.title, c.new_sha] for c in s.changed]
        if keep is not None:
            for c in list(s.changed):
                s.resolve(c, keep)
        return {"added": s.added, "known": s.known, "restored": s.restored, "missing": s.missing,
                "problems": [[p, w] for p, w in s.problems], "changed": changed}

    def rows(self):
        return plain(sorted([bool(getattr(r, f)) if f in ("missing", "drm") else getattr(r, f) for f in SHOWN]
                            for r in self.lib.rows()))

    def find(self, query, order, reverse):
        rows = self.library.filter_rows(sorted(self.lib.rows()), query)
        return [r.id for r in self.library.sort_rows(rows, order, reverse)]


class Test:
    def __init__(self, seed, dump, root):
        self.r = random.Random(seed)
        self.seed, self.number, self.log = seed, seed * 1000, []
        self.root = root
        self.books = os.path.join(root, "books")
        os.mkdir(self.books)
        self.data = [os.path.join(root, d) for d in ("theirs", "ours")]
        self.dump = dump
        self.open()
        self.texts = self.r.random() < 0.8
        self.theirs.lib.set_folder(self.books, self.texts)
        self.ours("folder", path=self.books, texts=self.texts)

    def open(self):
        self.theirs, self.ours = Reference(self.data[0]), Program(self.dump, self.data[1])

    def close(self):
        self.theirs.lib.close()
        self.ours.close()

    # ------------------------------------------------------------ the disk
    @staticmethod
    def is_refused(name, data):
        """A PDF with a damaged table of small objects gets a card only here, see compare.py."""
        from dorlib import bookinfo, books
        try:
            return name.endswith(".pdf") and not bookinfo.read(name, data)
        except books.BookError:
            return True

    def book(self):
        """(extension, data) of a small readable book."""
        while True:
            self.number += 1
            name, data, bad = samples.make(self.number)
            if self.is_refused(name, data):
                continue
            if not name.endswith((".epub", ".docx", ".odt", ".zip")) or not bad:
                return name.rsplit(".", 1)[-1] if not name.endswith(".fb2.zip") else "fb2.zip", data

    def words(self, most=4):
        return " ".join(self.r.choice(WORDS) for _i in range(self.r.randint(1, most)))

    def new_name(self, ext):
        folder = os.path.join(self.books, *self.r.choice([[], [], ["Папка"], ["a", "b"], ["Папка", ".hidden"]]))
        os.makedirs(folder, exist_ok=True)
        n = self.r.randrange(1000)
        name = "%s %d.%s" % (self.words(2).replace('"', ""), n, ext.upper() if self.r.random() < 0.1 else ext)
        if self.r.random() < 0.05 and sys.platform == "linux":
            name = "\udcca\udced" + name            # a name in another encoding
        return os.path.join(folder, ("." if self.r.random() < 0.03 else "") + name)

    def files(self):
        return sorted(os.path.join(b, n) for b, _d, names in os.walk(self.books) for n in names)

    def archive(self):
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
            for i in range(self.r.randint(0, 4)):
                ext, data = self.book()
                name = "%s%d.%s" % (self.r.choice(["", "Книги/", "__MACOSX/", "d/"]), i, ext)
                info = zipfile.ZipInfo(name.replace("Книги", "Книги" if self.r.random() < 0.5 else "x"))
                z.writestr(info, data, zipfile.ZIP_DEFLATED)
        data = out.getvalue()
        if self.r.random() < 0.3 and "Книги".encode() in data:
            # an old archive: the name is in CP866 and nothing tells about it
            data = data.replace("Книги".encode(), "Книги".encode("cp866") * 2)
            data = b"".join(self.without_flag(data))
        return data

    @staticmethod
    def without_flag(data):
        at = 0
        while True:
            found = [p for p in (data.find(b"PK\1\2", at), data.find(b"PK\3\4", at)) if p >= 0]
            if not found:
                yield data[at:]
                return
            p = min(found)
            flag = p + (8 if data[p:p + 4] == b"PK\1\2" else 6) + 1
            yield data[at:flag] + bytes([data[flag] & ~8])
            at = flag + 1

    def change_files(self):
        r, files = self.r, self.files()
        for _i in range(r.randint(1, 6)):
            n = r.random()
            if n < 0.45 or not files:
                ext, data = self.book()
                path = self.new_name(ext)
                self.write(path, data)
                if ext != "fb2.zip" and r.random() < 0.15:
                    self.write(os.path.splitext(path)[0] + ".opf", samples.Maker(self.number).opf()
                               if hasattr(samples.Maker, "opf") else OPF.encode())
            elif n < 0.5:
                self.write(self.new_name("zip"), self.archive())
            elif n < 0.6:
                self.pack(self.new_name("dlbook"))
            else:
                path = r.choice(files)
                if not os.path.exists(path):
                    continue
                if n < 0.67:
                    os.remove(path)
                elif n < 0.75:
                    shutil.copy(path, self.new_name(path.rsplit(".", 1)[-1]))
                elif n < 0.88:
                    os.replace(path, self.new_name(path.rsplit(".", 1)[-1]))
                elif n < 0.92:
                    os.utime(path, ns=(1, r.randrange(10 ** 18)))
                elif path.lower().endswith(".zip") and not path.lower().endswith(".fb2.zip"):
                    self.write(path, self.archive())
                else:
                    self.write(path, self.book()[1])

    def pack(self, path):
        """A book with a card and notes, written by one of the programs."""
        from dorlib import dlbook, scan
        r = self.r
        ext, data = self.book()
        name, cards = "x." + ext.replace("fb2.zip", "fb2"), [self.theirs.lib.get(row.id) for row in self.theirs.lib.rows()]
        if ext == "fb2.zip":
            data = b"<FictionBook><body><section><p>%d</p></section></body></FictionBook>" % self.number
        card = {"meta": {}, "edits": {}, "id": "x", "format": 1}
        if cards and r.random() < 0.7:
            card = r.choice(cards)
            for _f, place in self.theirs.library.locations(card):
                if os.path.exists(place["path"]) and r.random() < 0.9:
                    try:
                        name, data = scan.read_member(place["path"], place["member"])
                        break
                    except (KeyError, OSError, zipfile.BadZipFile):
                        pass
        # The reference sorts by the authors of the file then, and this program by those of the card.
        card["meta"].pop("authors", None)
        for f in r.sample(["title", "authors", "series", "genres", "note", "tags", "rating", "status", "position", "assessment",
                           "highlights", "bookmarks"], r.randint(0, 6)):
            self.theirs.library.set_value(card, f, self.junk() if r.random() < 0.3 else self.value(f))
        self.log.append("pack %s %s" % (name, card))
        cover, personal = r.choice([None, ("png", b"x")]), r.random() < 0.5
        self.log.append("write " + path)
        if r.random() < 0.5:
            dlbook.write(path, card, name, data, cover, personal)
        else:
            source = os.path.join(self.root, "packed")
            pathlib.Path(source).write_bytes(data)
            self.ours("pack", path=path, card=card, name=name, source=source, cover=cover and cover[0], personal=personal)
        with open(path, "rb") as f:
            packed = f.read()
        if r.random() < 0.1:
            packed = packed.replace(*r.choice([(b"dlbook.json", b"dlbook.jsoN"), (b"card.json", b"cart.json"), (b"book/", b"cook/")]))
        self.write(path, packed)

    def junk(self, depth=2):
        r = self.r
        if depth and r.random() < 0.6:
            keys = ["id", "place", "parts", "chapter", "block", "start", "exact", "percent", "color", "score", "similar", "title",
                    "author", "date", "genres", "knowledge", "series", "number", "summary"]
            return r.choice([[self.junk(depth - 1) for _i in range(r.randint(0, 3))],
                             {k: self.junk(depth - 1) for k in r.sample(keys, r.randint(0, 6))}])
        return r.choice([None, True, 0, 1, 7, -3, 2.5, 1e30, "", " ", "x", "good", "5/10", "a; b;a", " **bold**\n", "2025-01-02",
                         "none", "ЁЖ, ёж ,#x", "y" * 2000])

    def write(self, path, data):
        self.log.append("write " + path)
        with open(path, "wb") as f:
            f.write(data)
        # not the same time twice: a change within one tick of the clock would not be seen by either program
        self.number += 1
        os.utime(path, ns=(1, 1_600_000_000_000_000_000 + self.number * 1_000_000_700))

    # ------------------------------------------------------------ cards
    def value(self, field):
        r = self.r
        if field == "tags":
            return r.sample(TAGS, r.randint(0, 3))
        if field in ("authors", "genres"):
            return [self.words(3) for _i in range(r.randint(0, 3))]
        if field == "rating":
            return r.randint(0, 5)
        if field == "status":
            return r.choice(["new", "reading", "finished", "paused"])
        if field == "year":
            return r.choice(["1961", "c. 1850", "", "II в.", "1990-1991"])
        if field == "number":
            return r.choice(["1", "2", "10", "2.5", "x", ""])
        if field == "position":
            return {"chapter": 0, "block": 0, "start": 0, "percent": r.choice([0, 5, 33.3, 100])}
        if field == "opened":
            return "2025-01-0%dT00:00:00Z" % r.randint(1, 9)
        if field == "assessment":
            return {"score": r.choice([8, "7/10", 7.5, "x", 99]), "fame": r.randint(0, 6), "age": r.choice([0, "12+", 30])}
        if field == "highlights":
            return [{"id": str(i), "created": "", "changed": "", "color": "blue", "comment": self.words(), "chapter": "",
                     "percent": 1, "parts": [{"chapter": 0, "block": 0, "start": 0, "end": 3, "exact": self.words(2)}]}
                    for i in range(r.randint(0, 2))]
        if field == "bookmarks":
            return [{"id": str(i), "created": "", "changed": r.choice(["", "2025-01-01T00:00:00Z"]), "name": self.words(),
                     "chapter": "", "percent": 2.5, "place": {"chapter": 0, "block": i, "start": 1}} for i in range(r.randint(0, 2))]
        return self.words()

    def change_cards(self):
        ids = sorted(r.id for r in self.theirs.lib.rows())
        for book in self.r.sample(ids, min(len(ids), self.r.randint(0, 3))):
            fields = ["title", "authors", "series", "number", "year", "genres", "note", "tags", "rating", "status", "position",
                      "opened", "assessment", "highlights", "bookmarks", "publisher", "lang"]
            new = {f: self.value(f) for f in self.r.sample(fields, self.r.randint(1, 4))}
            self.log.append("card %s %s" % (book, new))

            def change(rec):
                for f, v in new.items():
                    self.theirs.library.set_value(rec, f, v)
            self.theirs.lib.update(book, change)
            self.ours("update", id=book, set=new)

    def remove_and_restore(self):
        ids = sorted(r.id for r in self.theirs.lib.rows())
        if ids and self.r.random() < 0.4:
            book = self.r.choice(ids)
            self.log.append("remove " + book)
            self.theirs.lib.remove(book)
            self.ours("remove", id=book)
        gone = sorted(r["id"] for r in self.theirs.lib.removed())
        if gone and self.r.random() < 0.3:
            book = self.r.choice(gone)
            self.log.append("restore " + book)
            self.same("restore", self.theirs.lib.restore(book), self.ours("restore", id=book))

    # ------------------------------------------------------------ comparing
    def same(self, what, theirs, ours):
        theirs, ours = plain(theirs), plain(ours)
        if theirs == ours:
            return
        print("=== seed %d, %s" % (self.seed, what))
        print("\n".join(self.log[-12:]).encode("utf-8", "replace").decode())
        if isinstance(theirs, list) and isinstance(ours, list):
            theirs, ours = [x for x in theirs if x not in ours] or theirs, [x for x in ours if x not in theirs] or ours
        print("theirs %.1500r\nours   %.1500r" % (theirs, ours))
        raise SystemExit(1)

    def cards(self, data, folder):
        out = {}
        base = pathlib.Path(data, folder)
        for f in base.iterdir() if base.exists() else []:
            if f.suffix != ".json":
                raise SystemExit("a strange file: %s" % f)
            out[f.stem] = json.loads(f.read_bytes())
            out[f.stem]["added"] = ""
        return out

    def query(self):
        r = self.r
        parts = []
        for _i in range(r.randint(1, 4)):
            word = r.choice(WORDS + TAGS + ["any", "none", "yes", ">=3", "<1900", "1800..1995", "3..", "=sf", ">", "", "e", "а"])
            if r.random() < 0.3 or " " in word:
                word = '"%s"' % word.replace('"', "") if r.random() < 0.9 else '"' + word
            if r.random() < 0.6:
                word = r.choice(FIELDS) + ":" + word
            parts.append(r.choice(["", "", "", "-", "NOT ", "(", "- ", "OR ", "AND "]) + word + r.choice(["", "", "", ")", " OR", "  "]))
        return " ".join(parts)

    def check(self):
        for folder in ("books", "removed"):
            a, b = (self.cards(d, folder) for d in self.data)
            self.same(folder, sorted(a), sorted(b))
            for i in a:
                self.same("card %s in %s" % (i, folder), a[i], b[i])
        rows = self.theirs.rows()
        ours = sorted(self.ours("rows"))
        for a, b in zip(rows, ours):
            for f, x, y in zip(SHOWN, a, b):
                self.same("row %s, %s" % (a[0], f), x, y)
        self.same("rows", rows, ours)
        keys = {r.id: self.theirs.library._keys(r.sort, r.series, r.number, r.title, r.lang) for r in self.theirs.lib.rows()}
        for _i in range(25):
            query, order, reverse = self.query(), self.r.choice(ORDERS), self.r.random() < 0.3
            a = self.theirs.find(query, order, reverse)
            b = self.ours("find", query=query, order=order, reverse=reverse)
            self.same("query %r" % query, sorted(a), sorted(b))
            self.same("order %s %s" % (order, reverse), [keys[i] for i in a], [keys[i] for i in b])
        found = self.theirs.library.categories(self.theirs.lib.rows())
        ours = self.ours("categories")
        self.same("categories", {k: sorted([str(v), n, q] for v, n, q in c) for k, c in found.items()},
                  {k: sorted(c) for k, c in ours.items()})

    def scan(self, **how):
        self.log.append("scan %s" % how)
        a, b = self.theirs.scan(**how), self.ours("scan", **{k: v for k, v in how.items() if v is not None})
        names = [[p for p, _w in s.pop("problems")] for s in (a, b)]
        self.same("scan", a, b)
        self.same("problems", *names)

    def back_up(self):
        """Each program reads the backup of the other one, and this program also the folder of Dornix Library."""
        from dorlib import backup, config
        files = [os.path.join(self.root, n) for n in ("theirs.zip", "ours.zip")]
        for _step in backup.Backup(self.theirs.lib, dict(config.DEFAULTS), files[0], False).run():
            pass
        count = len(self.cards(self.data[0], "books"))
        self.same("books in the backup", count, self.ours("backup", path=files[1]))
        for n, (how, path) in enumerate([("import", files[0]), ("replace", files[0]), ("import", self.data[0])]):
            data = os.path.join(self.root, "copy%d" % n)
            ours = Program(self.dump, data)
            got = ours(how, path=path)
            if how == "import":
                self.same("a new import", [count, 0, 0, 0, 0], got)
                self.same("the second import", [0, 0, count, 0, 0], ours(how, path=path))
            ours.close()
            for folder in ("books", "removed"):
                self.same("%s of %s: %s" % (how, path, folder), self.cards(self.data[0], folder), self.cards(data, folder))
        lib = self.theirs.library.Library(os.path.join(self.root, "restored"))
        archive = backup.Archive(files[1])
        restore = backup.Restore(lib, archive, dict(config.DEFAULTS))
        for _step in restore.run():
            pass
        restore.finish()
        archive.close()
        lib.close()

        def without_places(cards):          # the files that are gone are left out there
            for card in cards.values():
                for f in card["files"]:
                    f["locations"] = []
            return cards
        for folder in ("books", "removed"):
            a, b = (without_places(self.cards(d, folder)) for d in (self.data[1], os.path.join(self.root, "restored")))
            self.same("Dornix Library restores " + folder, b, a)

    def sha(self, place):
        from dorlib import scan
        try:
            return self.theirs.library.sha256(scan.read_member(place["path"], place["member"])[1])
        except (OSError, KeyError, zipfile.BadZipFile):
            return None

    def copy(self):
        """Both programs copy the books into folders of their own; then this one deletes the originals."""
        from dorlib import bookfolder
        own = [os.path.join(self.root, n) for n in ("their copies", "our copies")]
        self.theirs.lib.set_option(book_folder=own[0])
        copier = bookfolder.Copier(self.theirs.lib, sorted(bookfolder.without_copy(self.theirs.lib)))
        for _step in copier.run():
            pass
        found = bookfolder.Originals(self.theirs.lib, copier.copied)
        ours = self.ours("copy", path=own[1])
        self.same("copied", sorted(copier.copied), sorted(ours["copied"]))
        self.same("not copied", len(copier.failed), ours["failed"])
        self.same("originals", sorted(found.paths), sorted(ours["paths"]))
        self.same("kept", {k: sorted(v) for k, v in found.kept.items()}, {k: sorted(v) for k, v in ours["kept"].items()})
        self.same("size", found.size, ours["size"])

        def plain_name(name):
            """The programs copy the books in an order of their own, so of books with one name each gives "(2)" to another."""
            return re.sub(r" \(\d+\)(?=(\.[^.]*)?$)", "", name)

        def tree(folder):
            return sorted((plain_name(str(p.relative_to(folder))), p.read_bytes()) for p in pathlib.Path(folder).rglob("*") if p.is_file())
        self.same("the book folder", tree(own[0]), tree(own[1]))

        def cards(n):
            out = self.cards(self.data[n], "books")
            for card in out.values():
                for f in card["files"]:
                    for x in f["locations"]:
                        if x["path"].startswith(own[n]):
                            x["path"], x["mtime"] = plain_name(x["path"][len(own[n]):]), 0
            return out
        self.same("cards of the copies", cards(0), cards(1))
        # A file that has changed since the last scan may hold another book now: it stays.
        changed = {x["path"] for card in self.cards(self.data[0], "books").values() for f in card["files"] for x in f["locations"]
                   if x["path"] in found.paths and self.sha(x) != f["sha256"]}
        deleted, failed = self.ours("delete", ids=copier.copied)
        self.same("not deleted", sorted(changed), sorted(path for path, _why in failed))
        self.same("deleted", len(found.paths) - len(changed), deleted)
        for path in found.paths:
            self.same("is there " + path, path in changed, os.path.exists(path))
        for paths in found.kept.values():
            for path in paths:
                self.same("is there " + path, True, os.path.exists(path))
        readable = 0
        for card in self.cards(self.data[1], "books").values():
            for f in card["files"]:
                for x in f["locations"]:
                    if os.path.exists(x["path"]) and x["path"].startswith(own[1]):
                        self.same("the copy", f["sha256"], self.sha(x))
                        readable += 1
        self.same("books with a copy", len(copier.copied), readable)

    @staticmethod
    def dictionary(root, name):
        from dorlib import dictionaries
        source = os.path.join(root, name + ".dsl")
        with open(source, "w", encoding="utf-8") as f:
            f.write('#NAME "X"\n#INDEX_LANGUAGE "English"\n#CONTENTS_LANGUAGE "Russian"\n\ncat\n\tкот\n')
        dictionaries.folder = lambda: os.path.join(root, "dictionaries")
        dictionaries.add(source)
        os.remove(source)

    def back_up_books(self):
        """Each program takes the books out of the backup of the other one."""
        from dorlib import backup, config
        files = [os.path.join(self.root, n) for n in ("their books.zip", "our books.zip")]

        def there(data):
            return sorted(f["sha256"] for card in self.cards(data, "books").values() for f in card["files"]
                          if any(self.sha(x) == f["sha256"] for x in f["locations"]))
        for data, name in zip(self.data, ("their", "our")):
            self.dictionary(data, name)
        for _step in backup.Backup(self.theirs.lib, dict(config.DEFAULTS), files[0]).run():
            pass
        self.ours("backup", path=files[1], files=True)
        expected = [there(d) for d in self.data]
        with zipfile.ZipFile(files[1]) as z:
            self.same("a bad member", None, z.testzip())
        for name in ("books", "their copies", "our copies"):
            if os.path.exists(os.path.join(self.root, name)):       # there may have been nothing to copy
                os.rename(os.path.join(self.root, name), os.path.join(self.root, "gone " + name))
        for how in ("import", "replace"):
            data = os.path.join(self.root, "books by " + how)
            ours = Program(self.dump, data)
            ours(how, path=files[0], books=os.path.join(self.root, "folder by " + how))
            ours.close()
            self.same("books by " + how, expected[0], there(data))
            self.same("dictionaries by " + how, ["their.sqlite"], os.listdir(os.path.join(data, "dictionaries")))
        lib = self.theirs.library.Library(os.path.join(self.root, "restored books"))
        lib.set_option(book_folder=os.path.join(self.root, "their folder"))
        archive = backup.Archive(files[1])
        restore = backup.Restore(lib, archive, dict(config.DEFAULTS))
        for _step in restore.run():
            pass
        restore.finish()
        archive.close()
        lib.close()
        self.same("Dornix Library restores the dictionaries", ["our.sqlite"], os.listdir(os.path.join(self.root, "restored books", "dictionaries")))
        self.same("Dornix Library restores the books", expected[1], there(os.path.join(self.root, "restored books")))

    def run(self, steps):
        for _i in range(steps):
            self.change_files()
            self.scan(keep=self.r.choice([None, True, True, False]))
            self.check()
            self.change_cards()
            self.remove_and_restore()
            if self.files() and self.r.random() < 0.3:
                files = [f for f in self.files() if f.lower().endswith((".fb2", ".zip", ".txt", ".html", ".epub", ".dlbook"))]
                if files:
                    self.scan(file=self.r.choice(files))
            self.check()
            if self.r.random() < 0.3:
                self.close()
                if self.r.random() < 0.5:
                    self.log.append("a new index")
                    os.remove(os.path.join(self.data[0], "index.sqlite"))
                    os.remove(os.path.join(self.data[1], "index.sqlite"))
                self.open()
                self.check()
        self.back_up()
        books = len(self.cards(self.data[1], "books"))
        self.copy()
        self.back_up_books()
        self.close()
        return books


OPF = """<package xmlns:dc="http://purl.org/dc/elements/1.1/"><metadata><dc:title>Из OPF</dc:title>
<dc:creator>Анна Ким</dc:creator><dc:subject>полка</dc:subject><meta name="calibre:rating" content="8"/></metadata></package>"""


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--reference", required=True)
    p.add_argument("--dump", required=True)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--count", type=int, default=20)
    p.add_argument("--steps", type=int, default=8)
    args = p.parse_args()
    sys.path.insert(0, args.reference)
    books = 0
    for seed in range(args.first, args.first + args.count):
        root = tempfile.mkdtemp(prefix="dorli ")
        try:
            books += Test(seed, args.dump, root).run(args.steps)
        finally:
            shutil.rmtree(root, ignore_errors=True)
    print("%d libraries with %d books, no differences" % (args.count, books))


if __name__ == "__main__":
    main()
