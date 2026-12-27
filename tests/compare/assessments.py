"""Do both programs ask an AI for the same and read its answers in the same way?

Makes random answers of an AI with the mistakes that chats and copying make, and reads them with Dornix Library and
with tools/online_dump.cpp.
"""

import argparse
import json
import random
import subprocess
import sys

WORDS = ("sea Лем Солярис «да» deep-space strange {odd} [x] it’s null None 你好 the, end: /* no */ // it's 100% a#b ЁЖ tag. "
         "\u200b \u202e **bold** unknown n/a \u2014 \U0001f600").split(" ")


class Maker:
    def __init__(self, seed):
        self.r = random.Random(seed)

    def text(self, most=8):
        r = self.r
        s = " ".join(r.choice(WORDS) for _ in range(r.randint(0, most)))
        if r.random() < 0.15:
            s += r.choice(["\n", "\t", '"', '"quoted"', "\\", ";", " ; "]) + r.choice(WORDS)
        return s * (400 if r.random() < 0.01 else 1)

    def number(self, high):
        r = self.r
        n = r.randint(0, high)
        return r.choice([n, n, n, n + 0.5, str(n), "%d/%d" % (n, high), "%d+" % n, "%d-%d years" % (n, n + 2), "about %d" % n, -n,
                         "%d,7" % n, 1e300, n * 1000, None, True, [n], "", "٣", {"a": n}])

    def list(self, high=300):
        r = self.r
        if r.random() < 0.15:
            return "; ".join(self.text(3) for _ in range(3))
        return [r.choice([self.text(3), self.text(3), self.text(3), r.randint(0, 9), None, [self.text(2)]]) for _ in range(r.randint(0, 5))]

    def book(self, refs):
        r = self.r
        out = {"id": r.choice(refs + ["", None, "x", 5]), "title": r.choice(["Solaris", "Солярис", self.text(3), None]), "author": self.text(2),
               "knowledge": r.choice(["good", "Good", "some", "none", "NONE", "yes", 1]), "score": self.number(10), "fame": self.number(5),
               "age": self.number(18), "difficulty": r.choice(["easy", "medium", "Hard", "no"]),
               "first_published": r.choice([1961, "1961", "c. 1961", None, 1961.0]), "series": r.choice([None, "S", self.text(2)]),
               "number": self.number(9), "genres": self.list(), "tags": self.list(),
               "original_title": r.choice([None, "Solaris", self.text(2)]),
               "similar": [r.choice(["Eden", 7, None, {"title": self.text(2), "author": self.text(2), "why": self.text(4)}, {"author": "x"}])
                           for _ in range(r.randint(0, 5))]}
        for key in ("verdict", "summary", "fame_note", "age_note", "for_whom", "not_for", "model"):
            out[key] = r.choice([self.text(20), self.text(20), self.text(20), None, r.randint(1, 99), self.list()])
        for key in ("strengths", "weaknesses", "awards", "content_warnings"):
            out[key] = self.list()
        keys = [k for k in out if r.random() < r.choice([0.3, 0.9])] if r.random() < 0.4 else list(out)
        if r.random() < 0.2:
            r.shuffle(keys)
        return {k: out[k] for k in keys}

    def damaged(self, s):
        """The mistakes of chats."""
        r = self.r
        for _ in range(r.choice([0, 0, 1, 1, 2, 4])):
            at = r.randint(0, len(s))
            how = r.randrange(16)
            if how == 0:
                s = s.replace('"', "\u201c")
            elif how == 1:
                s = s.replace(': "', ": \u201c").replace('",', "\u201d,")
            elif how == 2:
                s = s.replace("]", ",]").replace("}", ",}")
            elif how == 3:
                s = s.replace(",\n", "\n", r.randint(1, 3))
            elif how == 4:
                s = s.replace("\n", " // a comment\n", r.randint(1, 3))
            elif how == 5:
                s = s.replace(" ", "\u00a0")
            elif how == 6:
                s = s[:at]
            elif how == 7:
                s = s[:at] + r.choice(list("{}[]\",:\\/\u201d\u00bb0a ")) + s[at:]
            elif how == 8:
                s = s[:at] + s[at + r.randint(1, 6):]
            elif how == 9:
                s = s.replace("null", "None").replace("true", "True")
            elif how == 10:
                s = s.replace('\\"', '"')
            elif how == 11:
                s = "Sure! {Here} it is [1]:\n```json\n" + s + "\n```\nMore?"
            elif how == 12:
                s = s.replace('"', "\u201e", 9).replace("\u201e", '"', 4)
            elif how == 13:
                s = s.replace("\\n", "\n")
            elif how == 14:
                s = s.replace("\n", "\r\n")
            else:
                s = s[:at] + "/* a comment */" + s[at:]
        return s

    def answer(self, refs, request):
        r = self.r
        books = [self.book(refs) for _ in range(r.choice([1, 1, 1, 2, 4]))]
        what = r.choice([books[0], books, {"books": books}, {"answer": books[0]}])
        s = json.dumps(what, ensure_ascii=r.random() < 0.1, indent=r.choice([None, 1, 2]))
        s = s.replace("\\ud83d\\ude00", "")           # Dornix Library loses such a pair when the JSON has mistakes
        s = self.damaged(s)
        if r.random() < 0.1:
            s = request + "\n" + s
        if r.random() < 0.1:
            s += "\n\n" + self.damaged(json.dumps(self.book(refs), ensure_ascii=False))
        return s if r.random() > 0.02 else r.choice([request, "", "words", "[[[" * 3000, '{"a": ' * 2000])

    def card(self, new_record, location, n):
        r = self.r
        info = {"title": r.choice(["Solaris", "Солярис", "Ёжик в тумане", self.text(4) or "x"]), "authors": [self.text(2)] if r.random() < 0.8 else [],
                "series": r.choice(["", "S"]), "number": r.choice(["", "2"]), "year": r.choice(["", "1961"]), "lang": r.choice(["", "ru"]),
                "publisher": self.text(2), "isbn": "", "genres": r.choice([[], ["sf", "Sea"]]),
                "annotation": r.choice(["", "Text ``` with a fence.\nTwo. " + "word " * r.randint(0, 900)]), "format": "epub", "drm": False, "sort": ""}
        rec = new_record(info, "%064x" % n, 10, location("/x/a.epub", "", 10, 1))
        rec["tags"] = r.choice([[], ["Sea", "mine"]])
        if r.random() < 0.3:
            rec["edits"]["title"] = self.text(3) or "y"
        return rec


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--reference", required=True, help="folder with the sources of Dornix Library")
    p.add_argument("--dump", required=True, help="the program online_dump")
    p.add_argument("--count", type=int, default=2000)
    p.add_argument("--first", type=int, default=0)
    args = p.parse_args()
    sys.path.insert(0, args.reference)
    from dorlib import ai, library
    ai.MARK = "Dorli book assessment request"
    clean = ai.clean

    def with_none(raw):                     # Dornix Library loses "knowledge": "none"
        out = clean(raw)
        if isinstance(raw.get("knowledge"), str) and raw["knowledge"].strip().lower() == "none":
            out["knowledge"] = "none"
        return out
    ai.clean = with_none

    tasks, expected = [], []
    for seed in range(args.first, args.first + args.count):
        m = Maker(seed)
        cards = [m.card(library.new_record, library.location, seed * 10 + i) for i in range(m.r.choice([1, 1, 3]))]
        lang = m.r.choice(["en", "ru", "fr"])
        request = ai.request(cards, lang)
        tasks.append({"do": "request", "cards": cards, "lang": lang})
        expected.append(request)
        text = m.answer([ai.ref(c["id"]) for c in cards], request)
        tasks.append({"do": "answers", "text": text, "card": cards[0]})
        got = {"looks": ai.looks_like_answer(text)}
        try:
            found, got["cut"] = ai.answers(text)
            got["books"] = []
            for raw in found:
                a = ai.clean(raw)
                got["books"].append({"assessment": a, "short": ai.short(dict(a, date="today")) if a else "",
                                     "offers": [list(o) for o in ai.offers(cards[0], a)], "name": ai.name(raw), "about": ai.about(raw, cards[0])})
        except ValueError as e:
            got["error"] = str(e)
        expected.append(got)
    done = subprocess.run([args.dump], input="".join(json.dumps(t) + "\n" for t in tasks).encode(), stdout=subprocess.PIPE, check=False)
    ours = [json.loads(line) for line in done.stdout.decode("utf-8").splitlines()]
    bad = 0
    for task, a, b in zip(tasks, expected, ours):
        if isinstance(b, dict):
            for book in b.get("books", []):
                if len(book["short"]) == 10 and book["short"].count("-") == 2:
                    book["short"] = "today"
        if a != b:
            bad += 1
            if bad <= 3:
                print("DIFFERENT\n  task: %r\n  Dornix Library: %r\n  ours: %r" % (task, a, b))
    if bad or len(ours) != len(tasks):
        sys.exit("%d of %d answers are different, the program has given %d" % (bad, len(tasks), len(ours)))
    read = sum("books" in a for a in expected if isinstance(a, dict))
    print("%d requests are the same; %d answers are read in the same way, %d of them have no assessment" % (args.count, args.count, args.count - read))


if __name__ == "__main__":
    main()
