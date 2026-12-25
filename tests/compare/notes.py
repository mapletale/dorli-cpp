"""Do both programs find a note at the same place, also after the text of the book has changed?

Makes random books, changes them (words come, go and are corrected, paragraphs move) and looks for random pieces of
the old text in the new one with Dornix Library and with tools/notes_dump.cpp.
"""

import argparse
import json
import os
import random
import subprocess
import sys

WORDS = ("дом река ветер ночь снова сказал она он тихо окно ёлка город the fox runs home again night river it’s e\u0301te\u0301 你好 "
         "слово[1] «да», (нет). конец— а—б — [12] ... fox[a1]! 1812 года\u00a0назад x_y \U0001f600 straße ΣΑΣ").split(" ")


def paragraph(r):
    text = " ".join(r.choice(WORDS) for _ in range(r.choice([0, 1, 3, 12, 40, 90])))
    if r.random() < 0.15 and text:
        text = (text + " ") * r.randint(2, 4)       # the same words again and again
    return text


def book(r):
    return [[r.choice(["", "Глава", "Глава " + r.choice(WORDS), "One"]), [paragraph(r) for _ in range(r.randint(0, 9))]]
            for _ in range(r.randint(1, 4))]


def changed(r, chapters):
    out = [[title, list(blocks)] for title, blocks in chapters]
    for _ in range(r.choice([0, 1, 1, 2, 5, 15])):
        title, blocks = r.choice(out)
        if not blocks:
            continue
        i = r.randrange(len(blocks))
        text = blocks[i]
        at = r.randint(0, len(text))
        how = r.randrange(8)
        if how == 0:
            del blocks[i]
        elif how == 1:
            blocks.insert(i, paragraph(r))
        elif how == 2:
            r.choice(out)[1].append(blocks.pop(i))
        elif how == 3:
            out.insert(r.randint(0, len(out)), [r.choice(["", "Новая"]), [paragraph(r)]])
        elif how == 4:
            blocks[i] = text[:at] + r.choice(WORDS) + text[at:]
        elif how == 5:
            blocks[i] = text[:at] + text[at + r.randint(1, 12):]
        elif how == 6:
            blocks[i:i + 1] = [text[:at], text[at:]]
        else:
            blocks[i] = text.replace(r.choice(WORDS), r.choice(WORDS))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference", required=True, help="folder with the sources of Dornix Library")
    ap.add_argument("--dump", required=True, help="the program notes_dump")
    ap.add_argument("--count", type=int, default=2000)
    ap.add_argument("--first", type=int, default=0)
    args = ap.parse_args()
    sys.path.insert(0, args.reference)
    from dorlib import anchors, books, notes

    def made(chapters):
        return books.Book("", "", [books.Chapter(title, [("p", t) for t in blocks]) for title, blocks in chapters])

    tasks, expected = [], []
    for seed in range(args.first, args.first + args.count):
        r = random.Random(seed)
        old = book(r)
        new = changed(r, old)
        before, after = made(old), made(new)
        parts = [(c, b, t) for c, b, t in anchors.blocks(before) if t]
        ranges = []
        for _ in range(12 if parts else 0):
            c, b, t = r.choice(parts)
            start = r.randrange(len(t))
            ranges.append([c, b, start, min(len(t), start + r.choice([1, 5, 20, 60, 200, 1500]))])
        found = [anchors.make(before, *x) for x in ranges]
        words = [[a, z, *notes.core(t, a, z)] for _c, _b, t in anchors.blocks(before) for a, z in notes.words(t)]
        tasks.append({"before": old, "after": new, "ranges": ranges})
        expected.append({"anchors": found, "words": words,
                         "places": [[as_list(anchors.resolve(after, a)), as_list(anchors.resolve_range(after, a))] for a in found]})
    data = "\n".join(json.dumps(t) for t in tasks) + "\n"
    out = subprocess.run([os.path.abspath(args.dump)], input=data.encode(), stdout=subprocess.PIPE, check=True).stdout
    given = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    assert len(given) == len(expected)
    wrong = places = lost = moved = 0
    for n, (task, a, b) in enumerate(zip(tasks, expected, given)):
        places += len(a["places"])
        lost += sum(x[1] is None for x in a["places"])
        moved += sum(x[1] is not None and x[1] != y for x, y in zip(a["places"], task["ranges"]))
        for key in a:
            for i, (x, y) in enumerate(zip(a[key], b[key])):
                if x != y:
                    print("book %d, %s %d: %r here, %r in the reference; %r" % (args.first + n, key, i, y, x, task["ranges"][i:i + 1]))
                    wrong += 1
            if len(a[key]) != len(b[key]):
                print("book %d: %d %s here, %d in the reference" % (args.first + n, len(b[key]), key, len(a[key])))
                wrong += 1
    print("%d places in %d books, %d moved, %d lost; differences: %s" % (places, len(tasks), moved, lost, wrong or "none"))
    sys.exit(bool(wrong))


def as_list(x):
    return None if x is None else list(x)


if __name__ == "__main__":
    main()
