"""Books for the comparison with Dornix Library: ordinary ones, careless ones and random ones.

The same number always gives the same book, so a difference can be looked at again.
"""

import io
import random
import struct
import zipfile
import zlib

LONG = ("Мы стояли в местечке. Жизнь армейского офицера известна. Утром ученье, манеж; "
        "обед у полкового командира или в трактире; вечером пунш и карты. ")
WORDS = ("слово Мир по-русски ёлка Ещё the Night e\u0301t\u00e9 日本語 «цитата» — … 12 № & < > \" ' а\u00adб \u00a0 \u200b "
         "Straße ﬁn Ы ВЫСТРЕЛ OK x\u2028y \U0001f600 &amp; &nbsp; &copy &eacute; &#8212; &#x41; &unknown; [1] * *** … ii").split(" ")
CODECS = ["utf-8", "cp1251", "koi8_r", "cp866", "utf-16", "utf-8-sig", "cp1252", "iso8859_5", "cp1250"]
XML_NAMES = {"cp1251": "windows-1251", "koi8_r": "KOI8-R", "utf-8-sig": "utf-8", "iso8859_5": "ISO-8859-5",
             "cp1252": "windows-1252", "cp1250": "windows-1250"}
FB2_NS = 'xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"'
W_NS = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
ODF_NS = ('xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:draw="urn:d" '
          'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:table="urn:t"')


def zipped(files, method=zipfile.ZIP_DEFLATED):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", method) as z:
        for name, data in files.items():
            z.writestr(zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0)), data, method)
    return out.getvalue()


class Maker:
    """Random pieces of markup. careless: the way real files are broken."""

    def __init__(self, seed, careless=False):
        self.r = random.Random(seed)
        self.careless = careless
        self.ids = ["n%d" % i for i in range(6)] + ["глава"]

    def text(self, low=0, high=9):
        out = " ".join(self.r.choice(WORDS) for _i in range(self.r.randint(low, high)))
        return out if self.careless else out.replace("&", "&amp;").replace("<", "&lt;")

    def some(self, make, low=0, high=4):
        return "".join(make() for _i in range(self.r.randint(low, high)))

    def tag(self, name, inside, attrs=""):
        if self.careless and self.r.random() < 0.03:
            return "<%s%s>%s" % (name, attrs, inside)
        if self.careless and self.r.random() < 0.02:
            return "%s</%s>" % (inside, name)
        return "<%s%s>%s</%s>" % (name, attrs, inside, name)

    def id(self):
        return ' id="%s"' % self.r.choice(self.ids) if self.r.random() < 0.3 else ""

    # ------------------------------------------------------------ FB2
    def fb2_inline(self, depth=0):
        n = self.r.random()
        if n < 0.55 or depth > 2:
            return self.text()
        if n < 0.65:
            return self.tag(self.r.choice(["emphasis", "strong", "sup", "code"]), self.fb2_line(depth + 1))
        if n < 0.72:
            return '<image l:href="#pic"/>'
        if n < 0.76:
            return "<!-- %s -->" % "note"
        href = self.r.choice(["#" + self.r.choice(self.ids), "http://x.org/?a=1&amp;b=2", "https://y.org", "other"])
        kind = self.r.choice(["", ' type="note"'])
        return self.tag("a", self.r.choice(["1", " 12 ", "[3]", self.text(1, 3), ""]), ' l:href="%s"%s' % (href, kind))

    def fb2_line(self, depth=0):
        return self.some(lambda: self.fb2_inline(depth) + self.r.choice(["", " ", "\n  "]), 0, 4)

    def fb2_p(self, name="p"):
        return self.tag(name, self.fb2_line(), self.id()) + self.r.choice(["", "\n", " tail "])

    def fb2_title(self):
        return self.tag("title", self.some(self.fb2_p, 0, 2))

    def fb2_block(self):
        n = self.r.random()
        if n < 0.5:
            return self.fb2_p()
        if n < 0.6:
            return self.r.choice(["<empty-line/>", '<image l:href="#pic"/>', "<p>* * *</p>", "<subtitle>***</subtitle>",
                                  "<p>.....</p>", "<p>**</p>"])
        if n < 0.67:
            return self.fb2_p("subtitle")
        if n < 0.8:
            stanza = lambda: self.tag("stanza", self.some(lambda: self.fb2_p("v"), 0, 4) + self.r.choice(["", self.fb2_title()]))
            return self.tag("poem", self.r.choice(["", self.fb2_title()]) + self.some(stanza, 0, 3) +
                            self.r.choice(["", self.fb2_p("text-author"), self.fb2_p("date")]))
        if n < 0.9:
            return self.tag(self.r.choice(["epigraph", "cite", "annotation"]),
                            self.some(self.fb2_block, 0, 2) + self.r.choice(["", self.fb2_p("text-author")]))
        row = lambda: self.tag("tr", self.some(lambda: self.fb2_p("td"), 0, 3))
        return self.tag("table", self.some(row, 0, 3))

    def fb2_section(self, depth=0):
        inside = self.r.choice(["", self.fb2_title()]) + self.some(self.fb2_block, 0, 6)
        if depth < 2:
            inside += self.some(lambda: self.fb2_section(depth + 1), 0, 2)
        return self.tag("section", inside, self.id()) + "\n"

    def fb2(self):
        name = lambda n: self.r.choice(["", self.tag(n, self.text(0, 2))])
        author = lambda: self.tag("author", name("first-name") + name("middle-name") + name("last-name") + name("nickname"))
        genre = lambda: self.tag("genre", self.r.choice(["sf", "prose_classic ", "other", "Моё", "", "LOVE"]))
        date = self.r.choice(["", "<date>1831 г.</date>", '<date value="1901-02-03">x</date>', "<date>12345</date>"])
        info = (self.some(genre) + self.some(author, 0, 3) + self.r.choice(["", self.fb2_p("book-title")]) + date +
                self.r.choice(["", self.tag("annotation", self.some(self.fb2_block))]) + "<lang>rus</lang>" +
                self.r.choice(["", '<coverpage><image l:href="#pic"/></coverpage>']) +
                self.r.choice(["", '<sequence name="Цикл" number="2"/>', '<sequence name=""/>']))
        paper = self.r.choice(["", "<publish-info><publisher>Наука</publisher><year>1978</year><isbn>5-02</isbn>"
                                   '<sequence name="Серия"/></publish-info>'])
        body = self.r.choice(["", self.fb2_title()]) + self.some(self.fb2_block, 0, 2) + self.some(self.fb2_section, 0, 5)
        more = self.r.choice(["", self.tag("body", self.fb2_title() + self.some(self.fb2_section, 0, 3), self.r.choice(
            [' name="notes"', ' name="Comments"', "", ' name="x"']))])
        picture = '<binary content-type="image/png" id="pic">iVBORw0K\nGgo=</binary>'
        return "<FictionBook %s><description><title-info>%s</title-info>%s</description><body>%s</body>%s%s</FictionBook>" % (
            FB2_NS, info, paper, body, more, picture)

    # ------------------------------------------------------------ HTML
    def html_inline(self, depth=0):
        n = self.r.random()
        if n < 0.5 or depth > 3:
            return self.text()
        if n < 0.62:
            return self.tag(self.r.choice(["i", "b", "span", "sup", "em", "font", "sup"]), self.html_line(depth + 1), self.id())
        if n < 0.72:
            return self.r.choice(["<br>", "<br/>", "<br />", '<img src="a.png" alt="x>y">', "<!-- c -->", "<wbr>", "<BR>"])
        href = self.r.choice(["#" + self.r.choice(self.ids), "http://x.org/?a=1&copy=2", "ch%d.xhtml" % self.r.randint(1, 3),
                              "ch1.xhtml#" + self.r.choice(self.ids), "../text/ch2.xhtml#n1", "javascript:x", "%D0%B0.html#n2"])
        kind = self.r.choice(["", ' epub:type="noteref"', ' role="doc-noteref"', ' name="n3"', ' class=x'])
        return self.tag("a", self.r.choice(["1", "<sup>2</sup>", "*", "[4]", self.html_line(depth + 1), ""]),
                        ' href="%s"%s' % (href, kind))

    def html_line(self, depth=0):
        return self.some(lambda: self.html_inline(depth) + self.r.choice(["", " ", "\n  "]), 0, 4)

    def html_block(self, depth=0):
        n = self.r.random()
        if n < 0.45 or depth > 3:
            return self.tag(self.r.choice(["p", "p", "P", "div", "center"]), self.html_line(), self.id()) + "\n"
        if n < 0.6:
            return self.tag("h%d" % self.r.randint(1, 6), self.html_line(), self.id())
        if n < 0.7:
            item = lambda: self.tag("li", self.html_line() + self.r.choice(["", self.html_block(depth + 1)]))
            return self.tag(self.r.choice(["ul", "ol"]), self.some(item, 0, 4))
        if n < 0.8:
            return self.r.choice(["<hr>", "<hr/>", "<p>* * *</p>", "text outside", "<style>p > a {}</style>", "<li>alone</li>",
                                  "<script>if (a < b) x('</p>')</script>", "<select><option>o</option></select>",
                                  "<textarea><b>t</b></textarea>", "<svg><title>s</title><path d='x'/></svg>",
                                  "<![CDATA[data]]>", "<?php echo 1 ?>", "< b", "</>", "</ p>", "<p id='a'title=b>q</p>",
                                  "<p id = n1 class>r</p>", "<p id='n2>s</p>", "<p/>t"])
        return self.tag(self.r.choice(["blockquote", "pre", "section", "table", "tr", "td", "aside"]),
                        self.html_line() + self.some(lambda: self.html_block(depth + 1), 0, 3), self.id())

    def html(self):
        head = self.r.choice(["", "<head><title>%s</title><meta name='author' content='A &amp; B'></head>" % self.text(0, 3),
                              '<head><meta charset="utf-8"><META NAME="description" content="d"></head>'])
        page = "<html lang=ru>%s<body>%s</body></html>" % (head, self.some(self.html_block, 0, 12))
        if self.careless and self.r.random() < 0.3:
            page = page[:self.r.randint(0, len(page))]
        return page

    def epub(self):
        pages = ["ch%d.xhtml" % i for i in range(1, self.r.randint(2, 5))] + self.r.choice([[], ["а.html"]])
        files = {"META-INF/container.xml": '<container><rootfiles><rootfile full-path="OEBPS/x.opf"/></rootfiles></container>'}
        point = lambda: (self.r.choice(["text/" + p for p in pages]) + self.r.choice(["", "#" + self.r.choice(self.ids)]),
                         self.r.choice(["Глава 1", "Chapter  Two", "слово", "Notes", ""]))
        points = [point() for _i in range(self.r.randint(0, 6))]
        kind = self.r.choice(["nav", "ncx", "none"])
        more = ""
        if kind == "nav":
            more = '<item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/>'
            files["OEBPS/nav.xhtml"] = '<html xmlns:epub="http://www.idpf.org/2007/ops"><nav epub:type="toc">%s</nav></html>' % (
                "".join('<li><a href="%s">%s</a></li>' % p for p in points))
        elif kind == "ncx":
            more = '<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>'
            files["OEBPS/toc.ncx"] = "<ncx><navMap>%s</navMap></ncx>" % "".join(
                '<navPoint><navLabel><text>%s</text></navLabel><content src="%s"/></navPoint>' % (b, a) for a, b in points)
        sort = self.r.choice(["", ' opf:file-as="Писатель, Иван"', ' opf:role="trl"'])
        facts = self.r.choice(["", "<dc:date>2001-05-06</dc:date><dc:subject>A, b</dc:subject><dc:subject>c</dc:subject>",
                               '<dc:identifier opf:scheme="ISBN">978-5</dc:identifier><dc:language>rus</dc:language>',
                               "<dc:identifier>urn:isbn:9780306406157</dc:identifier><dc:publisher>unknown</dc:publisher>",
                               '<meta name="calibre:series" content="S"/><meta name="calibre:series_index" content="3.0"/>',
                               '<meta property="belongs-to-collection" id="c">Ряд</meta>'
                               '<meta refines="#c" property="group-position">4</meta><meta name="calibre:rating" content="7"/>',
                               "<dc:description>&lt;p&gt;One&lt;br/&gt;two&lt;/p&gt; &amp;amp; x</dc:description>"])
        files["OEBPS/x.opf"] = (
            '<package xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:opf="http://www.idpf.org/2007/opf"><metadata>'
            "<dc:title>%s</dc:title><dc:creator%s>%s</dc:creator>%s</metadata><manifest>%s%s</manifest>"
            "<spine toc=\"ncx\">%s</spine></package>") % (
                self.r.choice(["The Tale", "Слово", ""]), sort, self.r.choice(["Иван Писатель", "Unknown", "A, B"]), facts,
                "".join('<item id="p%d" href="text/%s" media-type="application/xhtml+xml"/>' % (i, p) for i, p in enumerate(pages)),
                more, "".join('<itemref idref="p%d"/>' % i for i in range(len(pages))) + self.r.choice(["", '<itemref idref="x"/>']))
        for p in pages:
            files["OEBPS/text/" + p] = self.html()
        return zipped(files, self.r.choice([zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED]))

    # ------------------------------------------------------------ DOCX, ODT
    def docx_run(self):
        return "<w:r>%s</w:r>" % self.r.choice([
            "<w:t>%s</w:t>" % self.text(), "<w:t xml:space='preserve'> %s </w:t>" % self.text(), "<w:br/>", "<w:tab/>",
            '<w:br w:type="page"/>', "<w:noBreakHyphen/>", '<w:footnoteReference w:id="%d"/>' % self.r.randint(1, 4),
            '<w:endnoteReference w:id="1"/>', "<w:drawing/>"])

    def docx_p(self):
        look = self.r.choice(["", "", "", '<w:pPr><w:pStyle w:val="%s"/></w:pPr>' % self.r.choice(
            ["Heading1", "Heading2", "a3", "Title", "none", "Heading_1"]), '<w:pPr><w:outlineLvl w:val="%s"/></w:pPr>' %
            self.r.choice(["0", "1", "x"])])
        return "<w:p>%s%s</w:p>" % (look, self.some(self.docx_run, 0, 5))

    def docx(self):
        cell = lambda: "<w:tc>%s</w:tc>" % self.some(self.docx_p, 0, 2)
        table = lambda: "<w:tbl>%s</w:tbl>" % self.some(lambda: "<w:tr>%s</w:tr>" % self.some(cell, 0, 3), 0, 3)
        block = lambda: table() if self.r.random() < 0.1 else self.docx_p()
        style = lambda i, n: '<w:style w:styleId="%s"><w:name w:val="%s"/></w:style>' % (i, n)
        note = lambda i: '<w:footnote w:id="%d">%s</w:footnote>' % (i, self.some(self.docx_p, 0, 2))
        files = {"word/document.xml": "<w:document %s><w:body>%s</w:body></w:document>" % (W_NS, self.some(block, 0, 15)),
                 "word/styles.xml": "<w:styles %s>%s</w:styles>" % (W_NS, style("Heading1", "heading 1") + style(
                     "Heading2", "Heading 2") + style("a3", "Заголовок 3") + "<w:style w:styleId='q'/>"),
                 "word/footnotes.xml": "<w:footnotes %s>%s</w:footnotes>" % (W_NS, note(1) + note(2) + note(4)),
                 "docProps/core.xml": "<c><title>%s</title><creator>%s</creator><language>en</language></c>" % (
                     self.text(0, 3), self.text(0, 2))}
        for name in list(files)[1:]:
            if self.r.random() < 0.2:
                del files[name]
        return zipped(files)

    def odt_line(self, depth=0):
        note = "<text:note><text:note-citation>i</text:note-citation><text:note-body><text:p>%s</text:p></text:note-body></text:note>"
        piece = lambda: self.r.choice([
            self.text(), "<text:s/>", '<text:s text:c="3"/>', "<text:tab/>", "<text:line-break/>", note % self.text(),
            "<draw:frame>hidden</draw:frame> x", "<text:span>%s</text:span>" % (self.odt_line(depth + 1) if depth < 2 else "z"),
            '<text:s text:c="many"/>', "<text:bookmark-ref>r</text:bookmark-ref>"])
        return self.some(piece, 0, 5)

    def odt_block(self, depth=0):
        n = self.r.random()
        if n < 0.6 or depth > 2:
            return "<text:p>%s</text:p>" % self.odt_line()
        if n < 0.75:
            return '<text:h text:outline-level="%s">%s</text:h>' % (self.r.choice(["1", "2", "2", "3", "x"]), self.odt_line())
        if n < 0.85:
            return "<text:list><text:list-item>%s</text:list-item></text:list>" % self.some(lambda: self.odt_block(depth + 1), 0, 3)
        cell = lambda: "<table:table-cell>%s</table:table-cell>" % self.odt_block(depth + 1)
        return "<table:table><table:table-row>%s</table:table-row></table:table>" % self.some(cell, 0, 3)

    def odt(self):
        content = "<office:document-content %s><office:body><office:text>%s</office:text></office:body></office:document-content>"
        return zipped({"content.xml": content % (ODF_NS, self.some(self.odt_block, 0, 15)),
                       "meta.xml": "<m><title>%s</title><initial-creator>Кто-то</initial-creator></m>" % self.text(0, 3)})

    # ------------------------------------------------------------ plain text, Markdown
    def raw(self, low=0, high=9):
        return " ".join(self.r.choice(WORDS) for _i in range(self.r.randint(low, high)))

    def txt(self):
        indent = self.r.choice(["", "", "    ", "\t"])
        width = self.r.choice([50, 66, 100, 10000])
        out = []
        for _i in range(self.r.randint(0, 30)):
            n = self.r.random()
            if n < 0.15:
                out += [self.r.choice(["Глава 1", "ГЛАВА ВТОРАЯ", "IV", "Chapter X. Name", "12.", "3. Имя", "Part", "Partly so",
                                       "ВЫСТРЕЛ", "PART ONE,", "пролог", "Том", "Том1", "xiv. слово"])]
            elif n < 0.25:
                out += [self.r.choice(["* * *", "***", "-----", "....", "—", "=" * 41, "*  *"])]
            elif n < 0.35:
                out += [self.raw(1, 4) for _k in range(self.r.randint(2, 5))]
            else:
                text = LONG * self.r.randint(1, 4) + self.raw()
                line = indent
                for word in text.replace("по-русски", "по- русски").split(" "):
                    if len(line) + len(word) > width:
                        out.append(line)
                        line = ""
                    line += word + " "
                out.append(line)
            if self.r.random() < 0.7:
                out.append(self.r.choice(["", "", "  "]))
        if self.r.random() < 0.1:
            out = ["Title: X", "*** START OF THE PROJECT GUTENBERG EBOOK X ***"] + out + ["*** END OF THE PROJECT GUTENBERG EBOOK"]
        return self.r.choice(["\n", "\r\n", "\r"]).join(out)

    def md_piece(self):
        w = self.raw(1, 3)
        return self.r.choice([w, w, w, "**%s**" % w, "*%s*" % w, "_%s_" % w, "__%s__" % w, "~~%s~~" % w, "`%s`" % w, "``a`b``",
                              "[%s](http://x)" % w, "![p](a.png)", "[%s][A]" % w, "[b][]", "\\*not\\*", "<http://x.org/a_b_c>",
                              "<i>%s</i>" % w, "<br/>", "[^1]", "[^long]", "[^none]", "a_b_c", "2*3*4", "`", "<!-- c -->", "<a@b.c>",
                              "[^1](x)", "\ufdd07\ufdd1", "* a *", "\\"])

    def md_line(self):
        return self.r.choice(["", " "]).join(self.md_piece() for _i in range(self.r.randint(1, 5)))

    def md(self):
        out = []
        for _i in range(self.r.randint(0, 25)):
            line = self.md_line()
            out.append(self.r.choice([line, line, line, "", "", "# " + line, "## " + line, "### %s ##" % line, "- " + line, "2) " + line,
                                      "> " + line, ">> " + line, "---", "* * *", "===", "```", "~~~", "| a | %s |" % line, "|---|:-:|",
                                      "    " + line, "[a]: http://x.org 'Title'", "[B]: <y>", "[^1]: " + line, "[^long]: " + line,
                                      "   ", "#no", "#", "1. ", "+ " + line, "\t" + line, "![only](x.png)", "--"]))
        if self.r.random() < 0.2:
            out = ["---", "title: 'Имя'", "author: Кто", "date: 1854-08-09", "lang: ru", "---"] + out
        return self.r.choice(["\n", "\n", "\r\n"]).join(out)

    # ------------------------------------------------------------ books of other programs
    def fact(self):
        return self.r.choice(["", "Leo Tolstoy; A. Maude", "Simmons, Dan", "a, b, c", "War & Peace", "Unknown", "1989-05-26", "9780385249492",
                              "Microsoft Word - ch1.doc", "book.PDF", "ru", "<p>Seven &amp; one</p><p>two", "Мир", "a;b , c", "x" * 60,
                              self.text(0, 5)])

    def mobi(self):
        r = self.r
        codec = r.choice(["utf-8", "utf-8", "cp1252"])
        facts = [(r.choice([100, 101, 103, 104, 105, 106, 503, 524, 777]), self.fact().encode(codec, "replace"))
                 for _i in range(r.randint(0, 9))]
        if r.random() < 0.7:
            facts.append((201, struct.pack(">I", r.choice([0, 0, 0, 1, 9])) + b"!" * (r.random() < 0.1)))
        r.shuffle(facts)
        body = b"".join(struct.pack(">II", kind, len(v) + 8) + v for kind, v in facts)
        exth = b"EXTH" + struct.pack(">II", 12 + len(body), len(facts) + (r.random() < 0.05)) + body
        title = self.fact().encode(codec, "replace")
        head = bytearray(232)
        head[0:4] = r.choice([b"MOBI"] * 9 + [b"TEXT"])
        struct.pack_into(">I", head, 4, 232)
        struct.pack_into(">I", head, 12, 65001 if codec == "utf-8" else 1252)
        struct.pack_into(">I", head, 92, 1)
        struct.pack_into(">I", head, 112, r.choice([0x40, 0x40, 0x50, 0]))
        struct.pack_into(">II", head, 68, 16 + 232 + len(exth), len(title))
        first = struct.pack(">HHIHHHH", 1, 0, 0, 0, 4096, r.choice([0, 0, 0, 2]), 0) + bytes(head) + exth + title
        start = 78 + 16
        out = b"\0" * 60 + b"BOOKMOBI" + b"\0" * 8 + struct.pack(">H", 2)
        out += struct.pack(">II", start, 0) + struct.pack(">II", start + len(first), 0) + first
        return out + r.choice([b"\x89PNG\r\n", b"\xff\xd8\xff", b"text", b""]) + b"data" * r.randint(0, 9)

    azw3 = mobi

    def pdf_string(self):
        text, r = self.fact(), self.r
        if r.random() < 0.3:
            raw = r.choice([b"\xfe\xff" + text.encode("utf-16-be"), b"\xef\xbb\xbf" + text.encode("utf-8"), b"\xff\xfe" + text.encode("utf-16-le")])
            digits = raw.hex() if r.random() < 0.5 else raw.hex().upper()
            return b"<" + (digits[:9] + r.choice(["", " ", "\n"]) + digits[9:-1 if r.random() < 0.1 else None]).encode() + b">"
        out = b""
        for c in text.encode("latin-1", "replace"):
            c = bytes([c])
            n = r.random()
            if c in b"()\\" and n < 0.9:
                out += b"\\" + c
            elif n < 0.05:
                out += b"\\%03o" % c[0]
            elif n < 0.1:
                out += r.choice([b"\\n", b"\\\n", b"\\\r\n", b"(in)", b"\\7", b"\\b", b"\\t", b"\\q"]) + c
            else:
                out += c
        return b"(" + out + b")"

    def pdf(self):
        r = self.r
        gap = lambda: r.choice([b" ", b"\n", b"\r\n", b"  "])
        facts = b"<<" + b"".join(b" /" + k + r.choice([b"", b" ", b"\n"]) + self.pdf_string() for k in
                                 r.sample([b"Title", b"Author", b"Subject", b"Keywords", b"Producer", b"TitleX"], r.randint(0, 6))) + b" >>"
        out = b"%PDF-1.5\n" + b"4 0 obj << /Length 9 >> endobj\n" * r.randint(0, 2)
        number = r.choice([b"1", b"12", b"7"])
        if r.random() < 0.5:
            out += number + gap() + b"0" + gap() + b"obj" + r.choice([b"\n", b"", b" "]) + facts + gap() + b"endobj\n"
        else:
            other = b"<< /Producer (x) >> "
            table = r.choice([b"4 0 %s %d " % (number, len(other)), b"%s %d" % (number, len(other)), b"4 0 %s x " % number])
            packed = zlib.compress(table + other + facts)
            if r.random() < 0.1:
                packed = packed[:len(packed) // 2]
            out += b"3 0 obj\n<< /Type /ObjStm /N 2 /First %d%s >>" % (len(table), r.choice([b"", b" /Filter /FlateDecode", b" /X << /Y 1 >>"]))
            out += r.choice([b"", b"\n", b" "]) + b"stream" + r.choice([b"\n", b"\r\n"]) + packed + b"\nendstream\nendobj\n"
        if r.random() < 0.4:
            inner = "".join("<%s>%s</%s>" % (t, body, t) for t, body in (
                (t, r.choice([self.text(0, 4), "<r:Alt><r:li>%s</r:li><r:li>%s</r:li></r:Alt>" % (self.text(0, 3), self.text(0, 3)),
                              "<r:value>%s</r:value>" % self.text(0, 2), "3.0", "2001-02-03"]))
                for t in (r.choice(["dc:title", "dc:creator", "dc:subject", "dc:description", "dc:language", "dc:date", "c:series",
                                    "c:series_index", "dc:publisher", "x:isbn", "x:other"]) for _i in range(r.randint(0, 6)))))
            out += ("<x:xmpmeta xmlns:x='adobe:ns:meta/' xmlns:dc='http://purl.org/dc/elements/1.1/' xmlns:c='c' xmlns:r='r'>%s"
                    "</x:xmpmeta>\n" % inner).encode("utf-8")
        if r.random() < 0.1:
            out += b"trailer << /Info 99 0 R >>\n"
        out += b"trailer << /Info" + gap() + number + gap() + b"0" + gap() + b"R" + b" /Encrypt 5 0 R" * (r.random() < 0.1) + b" >>"
        return out

    def rtf(self):
        r = self.r
        codec = r.choice(["1251", "1252", "1250"])

        def coded(text):
            out = ""
            for c in text:
                if c in "\\{}":
                    out += "\\" + c
                elif c < "\x80":
                    out += c
                elif r.random() < 0.5 and c < "\U00010000":
                    out += "\\u%d%s" % (ord(c) if r.random() < 0.5 else ord(c) - 65536, r.choice(["?", "", " ", "\\'3f", " ?"]))
                else:
                    out += "".join("\\'%02x" % b for b in c.encode("cp" + codec, "replace"))
            return out
        out = "{\\rtf1\\ansi" + "\\ansicpg" * (r.random() < 0.8) + codec + "{\\fonttbl" + "{\\f1 Arial;}" * r.choice([1, 9, 6000]) + "}"
        out += "{\\info" + "".join("{\\%s %s}" % (k, coded(self.fact())) for k in
                                   r.sample(["title", "author", "subject", "title", "company"], r.randint(0, 5))) + "}"
        return (out + "text\\par}").encode("ascii")

    def djvu(self):
        return self.r.choice([b"AT&TFORM....DJVM", b"nothing"])

    def doc(self):
        return self.r.choice([b"\xd0\xcf\x11\xe0....", b"nothing"])


def encoded(r, text, xml=False):
    codec = r.choice(CODECS)
    data = text.encode(codec, "xmlcharrefreplace" if xml else "replace")
    if xml and r.random() < 0.9:
        name = XML_NAMES.get(codec, codec)
        if r.random() < 0.1:
            name = r.choice(["windows-1251", "utf-8", "no-such-encoding"])
        data = ('<?xml version="1.0" encoding="%s"?>\n' % name).encode("utf-8") + data if codec != "utf-16" else data
    return data


def spoiled(r, data):
    """The same file with a few random changes."""
    data = bytearray(data)
    for _i in range(r.randint(1, 4)):
        if not data:
            break
        at = r.randrange(len(data))
        size = r.choice([1, 1, 2, 12])
        n = r.random()
        if n < 0.4:
            data[at:at + size] = bytes(r.randrange(256) for _k in range(size))
        elif n < 0.6:
            del data[at:at + size]
        elif n < 0.8:
            data[at:at] = r.choice([b"<", b">", b"&", b"\0", b"\xff", b"\"", b"</p>", b"\xd0", b"]]>", b"<!--", b"'"])
        elif n < 0.9:
            del data[at:]
        else:
            other = r.randrange(len(data))
            data[at:at + 20] = data[other:other + 20]
    return bytes(data)


KINDS = ["fb2", "html", "epub", "docx", "odt", "txt", "md", "fb2.zip", "mobi", "pdf", "rtf", "azw3", "djvu", "doc"]
NAMES = ["Иван Петров - Цикл 02 - Книга", "book", "A, B - Title", "x.y", "Имя_файла [3]", "a - (Series #7) - b - c"]


def make(seed):
    """(name, data, was it spoiled) of the book with this number."""
    r = random.Random(seed)
    kind = KINDS[seed % len(KINDS)]
    maker = Maker(seed, careless=r.random() < 0.4)
    if kind in ("fb2", "fb2.zip"):
        data = encoded(r, maker.fb2(), xml=True)
        if kind == "fb2.zip":
            data = zipped({"readme.txt": "x", "Книга.fb2": data})
    elif kind in ("epub", "docx", "odt", "mobi", "azw3", "pdf", "rtf", "djvu", "doc"):
        data = getattr(maker, kind)()
    else:
        data = encoded(r, getattr(maker, kind)())
    bad = r.random() < 0.25
    if bad:
        data = spoiled(r, data)
    return "%s.%s" % (r.choice(NAMES), kind), data, bad
