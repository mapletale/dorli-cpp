"""Do both programs read dictionaries in the same way and find the same articles?

Makes small dictionaries of every format, plain, compressed and in archives, some of them damaged, adds them with
Dornix Library and with tools/online_dump.cpp, and looks for words and their forms. Dictionary forms and the text of
articles are compared without a dictionary too.
"""

import argparse
import bz2
import gzip
import io
import json
import lzma
import os
import random
import re
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile

from compare import plain

EN = "book go went gone look up mouse mice running run runs stopped falling happily Ice cream can't boy's x-ray tie lying 1.5 read".split()
FR = "œil yeux été étions château chevaux l'air qu'il belle mangeais jetterai achète espère envoie lune café naïve".split()
RU = ("книга книгами отцы огня ёлка елке за\u0301мок шёл пишу вижу люблю рисую встаю пеку упал нёс нужен улыбнулась моется окон писем "
      "красивейший синяя данный битый идя Москва кое\u2011кто людей").split()
WORDS = EN + FR + RU + ["Straße", "İ", "日本語", "ice  cream", "look up", "a(b)", "—"]
TEXTS = ["книга", "to go; to run", "<b>bold</b>", "a &amp; b", "&lt;x&gt;", "one\ntwo", "  deep\n    deeper", "\u2022", "1 < 2", "[m1]x", "~ y", "кот\r\nпёс", "\t tab"]


def number(n):
    s = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
    out = s[n % 64]
    while n >= 64:
        n //= 64
        out = s[n % 64] + out
    return out


class Maker:
    def __init__(self, seed):
        self.r = random.Random(seed)

    def word(self):
        r = self.r
        w = r.choice(WORDS)
        if r.random() < 0.15:
            w = w.capitalize()
        return w + " " + r.choice(WORDS) if r.random() < 0.1 else w

    def text(self):
        return self.r.choice([" ", "\n", ""]).join(self.r.choice(TEXTS) for _i in range(self.r.randint(0, 5)))

    def html(self, depth=3):
        r, out = self.r, []
        for _i in range(r.randint(0, 5)):
            tag = r.choice(["ol", "ul", "li", "div", "p", "b", "br", "td", "font class='x'", "k", "style", "h2", "LI", "script"])
            if r.random() < 0.4 or not depth:
                out.append(r.choice(TEXTS))
            elif r.random() < 0.15:
                out.append(r.choice(["<", "</"]) + tag + ">")
            else:
                out.append("<%s>%s</%s>" % (tag, self.html(depth - 1), tag.split()[0]))
        return "".join(out)

    def article(self, kind):
        if kind == "h" and self.r.random() < 0.2:
            return "/a/, /b/, /c/, /d/<br>" + self.html()
        return self.html() if kind in "hgx" else self.text()

    def fields(self, types):
        r, out = self.r, b""
        untyped = not types
        kinds = types or "".join(r.choice("mtlhgxykwrWP") for _i in range(r.randint(1, 3)))
        for i, k in enumerate(kinds):
            raw = self.article(k).encode()
            last = not untyped and i == len(kinds) - 1
            if untyped:
                out += k.encode()
            if k.isupper():
                out += struct.pack(">I", 3) + b"xyz" if not last else b"xyz"
            else:
                out += raw + (b"" if last or (untyped and i == len(kinds) - 1 and r.random() < 0.5) else b"\0")
        return out

    def damage(self, data):
        r = self.r
        if r.random() < 0.06 and data:
            at = r.randrange(len(data))
            return r.choice([data[:at], data[:at] + bytes([r.randrange(256)]) + data[at + 1:], b"", b"hello"])
        return data

    def stardict(self, stem):
        r = self.r
        wide, types = r.random() < 0.2, r.choice(["m", "h", "tm", "", "g", "x", "mh", "mW"])
        index, data = b"", b""
        words = [self.word() for _i in range(r.randint(0 if r.random() < 0.1 else 1, 30))]
        for w in words:
            raw = self.fields(types)
            index += w.encode() + b"\0" + struct.pack(">QI" if wide else ">II", len(data), len(raw))
            data += raw
        info = "StarDict's dict ifo file\nversion=2.4.2\n" + ("bookname=%s\n" % r.choice(["English - Russian", " Мой словарь ", "eng-rus x", ""])) + (
            "sametypesequence=%s\n" % types if types else "") + ("idxoffsetbits=64\n" if wide else "") + (
            "description=a<br>b &amp; c\nauthor=x\n" if r.random() < 0.3 else "")
        info = info.replace("\n", r.choice(["\n", "\r\n"]))
        out = {".ifo": self.r.choice([b"", b"\xef\xbb\xbf"]) + info.encode(), ".idx": index, ".dict": data}
        if r.random() < 0.3:
            out[".syn"] = b"".join(self.word().encode() + b"\0" + struct.pack(">I", r.randrange(len(words) + 2)) for _i in range(r.randint(0, 9)))
        if r.random() < 0.3:
            out[".dict.dz"] = gzip.compress(out.pop(".dict"))
        if r.random() < 0.2:
            out[".idx.gz"] = gzip.compress(out.pop(".idx"))
        return {stem + k: v for k, v in out.items()}, ".ifo"

    def dictd(self, stem):
        r = self.r
        data, index = b"", []
        entries = [(self.word(), None) for _i in range(r.randint(0 if r.random() < 0.1 else 1, 30))]
        if r.random() < 0.7:
            entries.insert(0, ("00-database-short", "00-database-short\n  %s\n" % r.choice(["English-French", "Словарь"])))
        if r.random() < 0.4:
            entries.insert(0, ("00-database-info", "About\n  it"))
        for w, t in entries:
            if t is None:
                t = r.choice([w, w.lower(), w + " /sound/ <n>", "x"]) + r.choice(["\n", "\n\n", ""]) + self.text()
            raw = t.encode()
            index.append("\t".join([w, number(len(data)), number(len(raw))] + ([self.word()] if r.random() < 0.1 else [])))
            data += raw
        out = {".index": ("\n".join(index) + "\n").encode(), ".dict": data}
        if r.random() < 0.5:
            out[".dict.dz"] = gzip.compress(out.pop(".dict"))
        return {stem + k: v for k, v in out.items()}, ".index"

    def dsl(self, stem):
        r = self.r
        lines = ['#NAME "%s"' % r.choice(["Mine (En-Ru)", "eng-fra", ""])] if r.random() < 0.95 else []
        if r.random() < 0.6:
            lines += ['#INDEX_LANGUAGE "%s"' % r.choice(["English", "Russian", "French", "Klingon"]), '#CONTENTS_LANGUAGE\t"Russian"']
        lines += [""]
        for _i in range(r.randint(0 if r.random() < 0.1 else 1, 25)):
            for _k in range(r.choice([1, 1, 1, 2])):
                w = self.word()
                lines.append(r.choice([w, w, w, "colo{u}(u)r", "a\\(b\\)", "x(%s)" % w, "\\#" + w, w + "\\ "]))
            for _k in range(r.randint(0, 5) if r.random() < 0.1 else r.randint(1, 5)):
                body = " ".join(r.choice(["[b]1.[/b]", "[trn]цвет[/trn]", "[s]x.wav[/s]", "~", "<<shade>>", "\\[skob\\]", "{{note}}", "[i]a[/i]",
                                          "\\~", "a\\\\b", "[c red]x[/c]", "&amp;", "слово"]) for _j in range(r.randint(1, 5)))
                lines.append(r.choice(["\t", " ", "\t\t"]) + r.choice(["", "[m1]", "[m3]"]) + body + r.choice(["", "[/m]"]))
            if r.random() < 0.2:
                lines.append("")
        codec = r.choice(["utf-16", "utf-8-sig", "utf-8", "utf-16-le"])
        data = r.choice(["\n", "\r\n"]).join(lines).encode(codec)
        return ({stem + ".dsl.dz": gzip.compress(data)}, ".dsl.dz") if r.random() < 0.2 else ({stem + ".dsl": data}, ".dsl")

    def make(self, folder):
        """The path of a dictionary or of an archive with it."""
        r = self.r
        stem = r.choice(["eng-rus", "Мой словарь", "freedict-eng-fra", "x.y", "_z_", "a b"])
        files, main = r.choice([self.stardict, self.dictd, self.dsl])(stem)
        files = {k: self.damage(v) for k, v in files.items()}
        if r.random() < 0.2:
            files.pop(r.choice(sorted(files)))
        if r.random() < 0.5 and files:
            how = r.choice([".zip", ".tar", ".tar.gz", ".tar.xz", ".tar.bz2", ".tgz"])
            out, prefix = io.BytesIO(), r.choice(["", "../../", "folder/", "очень длинное имя папки " * 6 + "/"])
            if how == ".zip":
                with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
                    for name, data in files.items():
                        z.writestr(prefix + name, data)
            else:
                with tarfile.open(fileobj=out, mode="w", format=r.choice([tarfile.GNU_FORMAT, tarfile.PAX_FORMAT, tarfile.USTAR_FORMAT if len(prefix) < 50 else tarfile.PAX_FORMAT])) as t:
                    for name, data in files.items():
                        info = tarfile.TarInfo(prefix + name)
                        info.size = len(data)
                        t.addfile(info, io.BytesIO(data))
            data = out.getvalue()
            data = {".gz": gzip.compress, ".tgz": gzip.compress, ".xz": lzma.compress, ".bz2": bz2.compress}.get(re.search(r"\.\w+$", how).group(), bytes)(data)
            files, stem, main = {"archive" + how: data}, "archive", how
        for name, data in files.items():
            with open(os.path.join(folder, name), "wb") as f:
                f.write(data)
        return os.path.join(folder, stem + main)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reference", required=True)
    ap.add_argument("--dump", required=True)
    ap.add_argument("--count", type=int, default=500)
    ap.add_argument("--first", type=int, default=0)
    args = ap.parse_args()
    sys.path.insert(0, args.reference)
    from dorlib import dictionaries, wordforms
    process = subprocess.Popen([args.dump], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def ours(**task):
        process.stdin.write(json.dumps(task).encode() + b"\n")
        process.stdin.flush()
        line = process.stdout.readline()
        if not line:
            raise SystemExit("the program has stopped at %.500r" % str(task))
        return json.loads(line)

    def same(what, theirs, mine):
        if plain(theirs) != mine:
            if isinstance(theirs, list) and isinstance(mine, list) and len(theirs) == len(mine):
                theirs, mine = next((a, b) for a, b in zip(theirs, mine) if plain(a) != b)
            raise SystemExit("%s:\ntheirs %.2500r\nours   %.2500r" % (what, theirs, mine))

    # Every irregular form, and stems with every ending.
    words = WORDS + [w for t in (wordforms._EN_IRREGULAR, wordforms._FR_IRREGULAR, wordforms._RU_IRREGULAR) for w in t]
    r = random.Random(args.first)
    for ends, stems in ((wordforms._EN_ENDINGS, EN), (wordforms._FR_ENDINGS, FR + ["mang", "jett", "èt", "ç"]),
                        (wordforms._RU_NOUNS + wordforms._RU_ADJECTIVES + wordforms._RU_SHORT + wordforms._RU_VERBS, RU + ["пиш", "люб", "отц", "пек", "а"])):
        words += [s + e + r.choice(["", "", "ся", "сь"] if ends[0][0] > "а" else [""]) for e, _l in ends for s in stems]
    words = [w for w in words if w]
    theirs = [[k, wordforms.irregular(k), wordforms.lemmas(k, "en"), wordforms.lemmas(k, "ru"), wordforms.lemmas(k, "fr")] for k in map(wordforms.key, words)]
    same("forms", theirs, ours(do="forms", words=words))

    good = bad = 0
    for seed in range(args.first, args.first + args.count):
        m = Maker(seed)
        for kind in "hgxm":
            text = m.html()
            same("seed %d, article %r" % (seed, text), dictionaries.plain(text, kind), ours(do="plain", text=text, kind=kind))
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
            path = m.make(folder)
            home = [os.path.join(folder, "theirs"), os.path.join(folder, "ours")]
            dictionaries.folder = lambda: home[0]
            try:
                d = dictionaries.add(path)
            except (dictionaries.DictError, OSError, EOFError, UnicodeError) as e:
                d = None
                why = e
            mine = ours(do="add", folder=home[1], file=path)
            if (d is None) != ("error" in mine):
                raise SystemExit("seed %d, %s: theirs %s, ours %s" % (seed, path, why if d is None else "is added", mine))
            if d is None:
                bad += 1
                continue
            good += 1
            for f in ("name", "about", "source", "target", "words"):
                same("seed %d, %s, %s" % (seed, path, f), getattr(d, f), mine[f])
            asked, lang = m.r.sample(WORDS, 25), m.r.choice(["", "en", "ru", "fr", "de"])
            if len(asked) > 20:
                asked.append("бо")
            same("seed %d, %s, found" % (seed, path), [[[list(a) for a in d.look_up(w, lang)], d.similar(w)] for w in asked],
                 ours(do="look_up", file=mine["file"], words=asked, lang=lang))
            # The files are the same, so each program reads the dictionaries of the other one.
            other = dictionaries.Dictionary(mine["file"])
            same("seed %d, the file" % seed, [[list(a) for a in d.look_up(w, lang)] for w in asked], [[list(a) for a in other.look_up(w, lang)] for w in asked])
    process.stdin.close()
    if process.wait():
        raise SystemExit("the program ended with an error")
    print("%d words have the same forms; %d dictionaries are read in the same way, %d are refused by both" % (len(words), good, bad))
    if good < args.count / 3:
        raise SystemExit("too few of them")


if __name__ == "__main__":
    main()
