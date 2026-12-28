"""Writes the first inputs for fuzz_data:  python tests/fuzz/data_seeds.py FOLDER"""

import bz2
import gzip
import hashlib
import io
import json
import lzma
import pathlib
import struct
import sys
import tarfile
import zipfile

folder = pathlib.Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=True)
made = 0


def save(kind, data):
    global made
    data = data.encode() if isinstance(data, str) else data
    (folder / ("data%d" % made)).write_bytes(bytes([kind]) + data)
    made += 1


def zipped(files):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in files.items():
            z.writestr(name, data)
    return out.getvalue()


def tarred(files):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w") as t:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(data)
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


def stardict(kind="m"):
    index = body = b""
    for word, text in (("cat", "кот"), ("go", "<b>идти</b>"), ("mouse", "мышь\nзверь")):
        text = text.encode() if kind else b"m" + text.encode() + b"\0h<i>x</i>\0"
        index += word.encode() + b"\0" + struct.pack(">II", len(body), len(text))
        body += text
    info = "StarDict's dict ifo file\nversion=2.4.2\nbookname=eng-rus\nwordcount=3\n" + ("sametypesequence=%s\n" % kind if kind else "")
    return {"x/eng-rus.ifo": info.encode(), "x/eng-rus.idx": index, "x/eng-rus.dict": body}


DSL = "#NAME \"X\"\n#INDEX_LANGUAGE \"English\"\n#CONTENTS_LANGUAGE \"Russian\"\n\ncat{s}\ncats\n\t[m1][b]кот[/b] <<mouse>>[/m]\n\nmouse (big)\n\t[trn]мышь[/trn]\n"
for files in (stardict(), stardict("h"), stardict(""), {"a.dsl": DSL.encode("utf-16")}, {"a.dsl.dz": gzip.compress(DSL.encode())},
              {"e.index": b"cat\tA\tF\nmouse\tF\tF\n", "e.dict": b"cat a\nmouse b\n"}, {"b.dsl": DSL.encode("cp1251", "replace")}):
    save(0, b"\0" + zipped(files))
    save(0, b"\1" + tarred(files))
    save(0, b"\3" + lzma.compress(tarred(files)))
save(0, b"\2" + DSL.encode())
save(0, b"\2" + DSL.encode("utf-16"))

anchor = {"chapter": 0, "block": 0, "start": 0, "end": 4, "exact": "Mice", "prefix": "", "suffix": " went"}
book = b"<FictionBook><body><section><p>Mice went home.</p></section></body></FictionBook>"
sha = hashlib.sha256(book).hexdigest()
card = {"format": 1, "id": sha[:32], "added": "2026-01-01T00:00:00Z", "opened": "2026-01-02T00:00:00Z",
        "meta": {"title": "Mice", "authors": ["Лем Станислав"], "sort": ["Лем Станислав"], "series": "S", "number": "2", "year": "1961", "lang": "en",
                 "publisher": "P", "isbn": "123", "genres": ["sf"], "annotation": "О мышах"},
        "edits": {"title": "Мыши"}, "status": "reading", "rating": 4, "tags": ["sea"], "note": "n",
        "files": [{"sha256": sha, "size": len(book), "type": "fb2", "drm": False,
                   "locations": [{"path": "/x/a.fb2", "member": "", "size": len(book), "mtime": 1}]}],
        "position": dict(anchor, percent=50.0, parser=4),
        "bookmarks": [{"id": "a", "created": "2026-01-01T00:00:00Z", "name": "b", "parts": [anchor], "anchor": anchor}],
        "highlights": [{"id": "h", "created": "2026-01-01T00:00:00Z", "color": "green", "comment": "c", "parts": [anchor]}], "corrections": [],
        "assessment": {"score": 8, "fame": 2, "age": 12, "verdict": "v", "tags": ["a"], "similar": [{"title": "t", "why": "w"}], "date": "2026-01-01"}}
text = json.dumps(card, ensure_ascii=False)
save(4, text)
save(4, json.dumps(dict(card, tags=5, rating="x", highlights=[{"id": 1}], edits={"authors": "one"})))
for more in ({}, {"files/a/b.fb2": book, "library/dictionaries/x.sqlite": b"no", "library/removed/" + "1" * 32 + ".json": text.replace(sha[:32], "1" * 32)}):
    save(1, zipped(dict({"dorlib-backup.json": json.dumps({"dorlib_backup": 1, "program": "x", "created": "2026", "format": 1, "books": 1, "with_files": True,
                                                              "files": {sha: "files/a/b.fb2"}}),
                         "library/library.json": json.dumps({"format": 1, "folders": [{"path": "/x", "texts": True}],
                                                             "virtual_libraries": [{"name": "v", "query": "tag:a"}]}),
                         "library/books/%s.json" % sha[:32]: text}, **more)))
save(2, zipped({"dlbook.json": json.dumps({"dlbook": 1, "program": "x", "book": "book/a.fb2", "sha256": sha}), "card.json": text, "book/a.fb2": book}))

answer = json.dumps(dict(card["assessment"], id="x", title="Solaris", knowledge="good", series="S", first_published=1961), indent=1)
for s in (answer, "[" + answer + "]", "Sure:\n```json\n" + answer.replace(",\n", "\n", 2) + "```", answer.replace('"', "\u201c"), answer[:200]):
    save(3, s)
for s in ('author:лем (tag:sf OR tag:"=War prose") -year:<1970 rating:>=4', "tag:none series:any read:>50", '"война и мир" status:reading added:2026..', "ai:>=8 fame:4 note:x", "((("):
    save(5, s)
for s in ({"docs": [{"key": "/works/OL1W", "title": "Solaris", "author_name": ["Lem"], "first_publish_year": 1961, "subject": ["sea"], "isbn": ["1"]}]},
          {"description": {"value": "d"}, "subjects": ["a"]}, [{"work_id": 1, "rusname": "Солярис", "name": "Solaris", "year": 1961, "autor1_rusname": "Лем"}],
          {"items": [{"volumeInfo": {"title": "Solaris", "authors": ["Lem"], "publishedDate": "1961-01", "description": "<b>d</b>", "industryIdentifiers": [{"identifier": "1"}]}}]},
          {"work_description": "[b]d[/b]", "classificatory": {"genre_group": [{"genre": [{"label": "sf"}]}]}},
          [{"name": "eng-rus", "headwords": "4", "releases": [{"platform": "stardict", "date": "2", "URL": "https://x.org/a.tar.xz", "size": "1", "checksum": "0" * 128}]}]):
    save(6, json.dumps(s, ensure_ascii=False))
for s in ("\x1b[A\x1bOP\x1b[1;5C\x1b[200~вставка\r\x1b[201~q", "\x1b[<0;10;5M\x1b[<0;10;5m", "\x1b[27;5;9~\x1b[97;5u", "\x1b\x1b[Дё\x7f\t\r", "\x1b[M !!"):
    save(7, s)
save(8, json.dumps({"language": "ru", "theme": "modern", "page_width": 70, "sources_off": ["FantLab"], "mouse": False, "new": {"a": 1}}))
for s in ("<b>a</b> &amp; <i>b</i><br>c", "[m1][b]кот[/b] {{x}} <<y>>[/m]", "книгами", "went", "chevaux", "running\nstopped"):
    save(9, s)
plain = tarred({"a/b.txt": b"text", "c": b"x" * 600})
for data in (plain, gzip.compress(plain), bz2.compress(plain), lzma.compress(plain), gzip.compress(b"a") + gzip.compress(b"b")):
    save(10, data)
