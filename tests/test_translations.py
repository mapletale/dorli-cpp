"""Every text of the interface is in the table of translations, with the same places for values and one hot letter."""

import pathlib
import re

SRC = pathlib.Path(__file__).resolve().parent.parent / "src"
LITERAL = r'"((?:[^"\\]|\\.)*)"'
CALL = re.compile(r'(?:\btr|\bto_translate|BookError|LibraryError)\(((?:\s*%s)+)\s*\)' % LITERAL.replace("(", "(?:", 1))
# said by the parts of the program that know nothing about languages
REASONS = {"no text inside", "the folder is not available", "the file is too large", "no book inside the archive"}
NOT_SHOWN = {"...", "damaged file: no text inside", "not a card"}


def table():
    text = (SRC / "translations.inc").read_text(encoding="utf-8")
    rows = re.findall(r"\{%s,\s*%s,\s*%s\}," % (LITERAL, LITERAL, LITERAL), text)
    assert len(rows) == text.count("},\n")
    return rows


def used():
    found = set(REASONS)
    for file in [*SRC.glob("*.cpp"), *SRC.glob("*.h")]:
        for call in CALL.finditer(file.read_text(encoding="utf-8")):
            found.add("".join(re.findall(LITERAL, call.group(1))))
    return found - NOT_SHOWN


def test_the_table_is_complete():
    rows = [row[0] for row in table()]
    assert len(rows) == len(set(rows))
    assert set(rows) == used()


def test_translations_have_the_same_form():
    for english, *others in table():
        for text in others:
            assert re.findall(r"%[sd%]", text) == re.findall(r"%[sd%]", english), english
            assert ("&" in text) == ("&" in english), english
            assert text.startswith(" ") == english.startswith(" ") and text.endswith(" ") == english.endswith(" "), english


def test_hot_letters_of_a_menu_differ():
    source = (SRC / "app.cpp").read_text(encoding="utf-8")
    source = source[source.index("App::menus()"):source.index("return all;")]
    names = {row[0]: row for row in table()}
    menus, titles = re.split(r"\n        \{(?=to_translate)", source)[1:], []
    for menu in menus:
        labels = re.findall(r"to_translate\(%s\)" % LITERAL, menu)
        titles.append(labels[0])
        check(labels[1:], names)
    assert len(titles) == 5
    check(titles, names)


def test_hot_letters_of_buttons_differ():
    names = {row[0]: row for row in table()}
    for file in SRC.glob("*.cpp"):
        for call in re.findall(r"\{((?:\s*to_translate\(%s\),?){2,})\s*\}" % LITERAL.replace("(", "(?:", 1), file.read_text("utf-8")):
            labels = re.findall(LITERAL, call)
            if all("&" in label for label in labels):
                check(labels, names)


def check(labels, names):
    for language in range(3):
        texts = [names[label][language] for label in labels]
        letters = [text[text.index("&") + 1].lower() for text in texts]
        assert len(set(letters)) == len(letters), (texts, letters)
