"""Do both programs understand the answers of the sites with facts about books in the same way?

Makes answers of Open Library, FantLab and Google Books, with parts of them missing or strange, and gives them to Dornix
Library and to tools/online_dump.cpp. The network is not used.
"""

import argparse
import json
import random
import subprocess
import sys
import types
import urllib.parse

WORDS = ["Солярис", "Solaris", "The", "tale", "Лем", "Станислав", "Lem", "Stanisław", "ёлка", "Елка", "l'air", "a", "&amp;", "<b>x</b>",
         "Straße", "STRASSE", "2", "«Дом»", "[i]y[/i]", "line<br>next", "1 &lt; 2", "&nbsp;", "\n", "---", "\u00a0"]
YEARS = [1961, "1961", "2002-11-20", "", None, 0, "c. 850", "12345", "in 1999?", "١٩٦١"]
LANGS = ["rus", "eng", "pol", "ru", "", "Русский", "fre"]


class Maker:
    def __init__(self, seed):
        self.r = random.Random(seed)

    def text(self, most=4):
        r = self.r
        return None if r.random() < 0.08 else "" if r.random() < 0.05 else " ".join(r.choice(WORDS) for _i in range(r.randint(1, most)))

    def list(self, make, most=3):
        return None if self.r.random() < 0.1 else [make() for _i in range(self.r.randint(0, most))]

    def some(self, d):
        """Without some of the keys."""
        return {k: v for k, v in d.items() if self.r.random() > 0.1}

    def query(self):
        r = self.r
        return {"title": self.text() or "", "author": self.text(2) or "", "isbn": r.choice(["", "", "978-0-15-602760-1", "x 1X"]),
                "year": r.choice(["", "1961"])}

    def open_library(self):
        r = self.r
        subject = lambda: r.choice(["Fiction", "nyt:x=1", "Accessible book", "In library", "Open Library Staff Picks", "a=b", self.text() or "x"])
        return self.some({"docs": self.list(lambda: self.some({
            "key": r.choice(["/works/OL1W", "/books/x", None]), "title": self.text(), "author_name": self.list(self.text),
            "first_publish_year": r.choice(YEARS), "language": self.list(lambda: r.choice(LANGS)), "subject": self.list(subject, 9),
            "publisher": self.list(self.text, 2), "isbn": self.list(lambda: r.choice(["1", "9780156027601"]), 2)}), 12)})

    def fantlab(self):
        r = self.r
        found = [self.some({"work_id": r.choice(["3104", 3104]), "rusname": self.text(), "name": self.text(),
                            "all_autor_rusname": r.choice([self.text(), "Лем, Ким , ,"]), "all_autor_name": self.text(),
                            "year": r.choice(YEARS)}) for _i in range(r.randint(0, 12))]
        return found if r.random() < 0.6 else self.some({"matches": found})

    def google(self):
        r = self.r
        book = lambda: self.some({
            "title": self.text(), "subtitle": self.text(), "authors": self.list(self.text), "publishedDate": r.choice(["2002-11-20", "1961", None]),
            "publisher": self.text(), "language": r.choice(LANGS), "description": self.text(20),
            "industryIdentifiers": self.list(lambda: self.some({"type": r.choice(["ISBN_10", "ISBN_13", "OTHER"]), "identifier": str(r.randrange(99))})),
            "categories": self.list(lambda: r.choice(["Fiction / Science Fiction / General", "x", "/", "Sci-Fi/Лем"]))})
        return self.some({"items": self.list(lambda: self.some({"volumeInfo": book()}), 12)})

    def details(self):
        r = self.r
        if r.random() < 0.4:
            text = r.choice(["", "\n----------\nAlso in: x", "\r\n-----\r\n[1]: http://x", "\n ------\n"])
            about = (self.text(20) or "") + text
            return "Open Library", {"title": "x", "key": r.choice(["/works/OL1W", "/books/1", None])}, self.some(
                {"description": r.choice([about, {"type": "/type/text", "value": about}, None])})
        group = lambda: self.some({"label": r.choice(["Жанры/поджанры", "Возраст", None]), "genre": self.list(lambda: self.some({"label": self.text()}), 5)})
        return "FantLab", {"title": "x", "authors": [self.text()], "key": r.choice(["3104", 3104, None, 0])}, self.some({
            "work_description": self.text(20), "authors": self.list(lambda: self.some({"name": self.text()})),
            "classificatory": r.choice([None, {"genre_group": self.list(group, 4)}]),
            "work_root_saga": self.list(lambda: self.some({"work_name": self.text(), "work_type": r.choice(["Цикл", "Роман"])}))})


class Fetch:
    def __init__(self, answers, key):
        self.answers, self.cfg, self.asked = answers, {"google_key": key}, []

    def json(self, url, params=None):
        self.asked.append(url + ("?" + urllib.parse.urlencode(params) if params else ""))
        return json.loads(json.dumps(next(v for k, v in self.answers.items() if k in url)))


def facts_of(job):
    while not job.done():
        pass
    return [{k: f[k] for k in ("title", "series", "number", "year", "lang", "publisher", "isbn", "annotation", "authors", "tags", "source")}
            for f in job.results]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference", required=True)
    ap.add_argument("--dump", required=True)
    ap.add_argument("--count", type=int, default=2000)
    ap.add_argument("--first", type=int, default=0)
    args = ap.parse_args()
    sys.path.insert(0, args.reference)
    from dorlib import sources
    from dorlib.registry import registry
    tidy = sources.tidy         # a book that has no title after its tags are gone is not shown in this program
    sources.tidy = lambda facts, source: next((f for f in [tidy(facts, source)] if f and f["title"]), None)
    all_sources = registry.sources[:3]
    process = subprocess.Popen([args.dump], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def ours(**task):
        process.stdin.write(json.dumps(task).encode() + b"\n")
        process.stdin.flush()
        return json.loads(process.stdout.readline())
    refused = found = 0
    for seed in range(args.first, args.first + args.count):
        m = Maker(seed)
        if m.r.random() < 0.6:
            answers = {"openlibrary": m.open_library(), "fantlab": m.fantlab(), "googleapis": m.google()}
            fetch, query = Fetch(answers, m.r.choice(["", "ключ&1"])), m.query()
            job = sources.Job([(s, lambda s=s: s.search(dict(query), fetch)) for s in all_sources], query)
            theirs = facts_of(job)
            got = ours(do="search", query=query, answers=answers, key=fetch.cfg["google_key"])
        else:
            name, facts, answer = m.details()
            source = next(s for s in all_sources if s.name == name)
            fetch = Fetch({"http": answer}, "")
            job = sources.Job([(types.SimpleNamespace(name=name), lambda: [source.details(dict(facts), fetch)])])
            theirs = facts_of(job)
            got = ours(do="details", source=name, facts=facts, answer=answer)
        if job.errors:              # the reference gives up when a part is missing, this program takes the rest
            refused += 1
            continue
        found += len(theirs)
        for what, a, b in (("facts", theirs, got["found"]), ("errors", [], got["errors"]), ("addresses", sorted(fetch.asked), sorted(got["asked"]))):
            if a != b:
                diff = [(x, y) for x, y in zip(a, b) if x != y] or (a, b)
                raise SystemExit("seed %d, %s:\n%s" % (seed, what, str(diff[0])[:3000]))
    process.stdin.close()
    if process.wait():
        raise SystemExit("the program ended with an error")
    print("%d answers with %d books are understood in the same way, %d more are refused by the reference" % (args.count - refused, found, refused))
    if refused > args.count / 2 or not found:
        raise SystemExit("too few of them")


if __name__ == "__main__":
    main()
