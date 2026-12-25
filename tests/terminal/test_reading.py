"""Reading and notes in a real terminal."""

import json
import random
import time

import pytest

from test_windows import (DOWN, ENTER, ESC, OFFER, TAB, WINDOWS, cards, close, escape, keys, mouse, window)  # noqa: F401

END, PGDN, SHIFT_DOWN, SHIFT_RIGHT, CTRL_N, F2, F9 = "\x1b[F", "\x1b[6~", "\x1b[1;2B", "\x1b[1;2C", "\x0e", "\x1bOQ", "\x1b[20~"

BOOK = """<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info>
<author><first-name>Анна</first-name><last-name>Ким</last-name></author><book-title>Лиса</book-title></title-info></description>
<body>%s</body><body name="notes"><section id="n1"><title><p>1</p></title><p>Рыжий зверь.</p></section></body></FictionBook>"""


@pytest.fixture
def books(tmp_path):
    folder = tmp_path / "Книги"
    folder.mkdir()
    chapters = "".join("<section><title><p>Глава %d</p></title>%s</section>" % (c, "".join(
        "<p>Абзац %d%02d%s: лиса бежала домой через тёмный лес, 你好.</p>" % (c, i, '<a l:href="#n1" type="note">[1]</a>' if i == 1 else "")
        for i in range(1, 60))) for c in (1, 2, 3))
    (folder / "лиса.fb2").write_text(BOOK % chapters, encoding="utf-8")
    return folder


def opened(window, books, **kw):
    t = window(books, **kw)
    keys(t, ("", "New books: 1"), (ENTER, "1 of 1"), (ENTER, "Page 1"))
    return t


def the_card(tmp_path):
    return next(iter(cards(tmp_path).values()))


def test_read_and_continue(window, books, tmp_path):
    t = opened(window, books)
    keys(t, (TAB, "Contents"), ("глава 2", "Глава 2  "), (ENTER, "Абзац 201"), (PGDN, "Абзац 225"))
    page = t.picture()
    escape(t)
    t.wait_for("1 of 1")
    close(t)
    assert the_card(tmp_path)["position"]["chapter"] == 1
    assert the_card(tmp_path)["status"] == "reading"
    t = window()
    keys(t, ("", "1 of 1"), (F9, "Continue reading"), (ENTER, "Абзац 225"))
    assert t.picture() == page
    keys(t, (END, "100%"), (ESC, "Mark the book as finished"), ("y", "Finished"))
    close(t)


def test_the_place_is_saved_by_itself(window, books, tmp_path):
    """Neither the end of the terminal nor of the program loses it."""
    t = opened(window, books)
    keys(t, (TAB, "Contents"), ("глава 3", "Глава 3  "), (ENTER, "Абзац 301"))
    time.sleep(2.5)
    assert the_card(tmp_path)["position"]["chapter"] == 2
    if WINDOWS:
        t.process.terminate(force=True)
    else:
        t.signal("SIGKILL")
    end = time.time() + 5
    while t.alive() and time.time() < end:
        time.sleep(0.02)
    t = window()
    keys(t, ("", "1 of 1"), (ENTER, "Абзац 301"))


@pytest.mark.skipif(WINDOWS, reason="there are no signals")
def test_the_place_is_saved_when_the_terminal_closes(window, books, tmp_path):
    t = opened(window, books)
    keys(t, (END, "100%"))
    t.signal("SIGHUP")
    t.wait_exit()
    assert the_card(tmp_path)["position"]["percent"] == 100


def test_notes(window, books, tmp_path):
    t = opened(window, books)
    keys(t, (PGDN, "Абзац 101"), (ENTER, "1-6 color"), (DOWN, "1-6 color"), (SHIFT_RIGHT, "Words selected: 2"), ("2", "Highlighted: green"),
         ("c", "Ctrl+Z"), ("Рыжая 狐", "Рыжая 狐"))
    t.send(F2)
    t.wait_for("* Рыжая 狐")
    escape(t)
    keys(t, ("b", "Name (may"), ("Метка", "Метка"), (ENTER, "The bookmark is saved"), ("l", "2 / 2"), (TAB, "1 / 2"))
    escape(t)
    t.wait_for("Page")
    escape(t)
    t.wait_for("1 of 1")
    keys(t, (CTRL_N, "2 / 2"), ("рыжая", "1 / 2"), (ENTER, "* Рыжая 狐"))
    escape(t)
    escape(t)
    t.wait_for("1 of 1")
    close(t)
    card = the_card(tmp_path)
    assert [n["name"] for n in card["bookmarks"]] == ["Метка"]
    assert card["highlights"][0]["comment"] == "Рыжая 狐" and card["highlights"][0]["color"] == "green"
    assert card["highlights"][0]["parts"][0]["exact"].startswith("Абзац 102")


@pytest.mark.skipif(WINDOWS, reason="there are no signals")
@pytest.mark.parametrize("name", ["SIGHUP", "SIGTERM"])
def test_a_comment_in_a_book_outlives_the_terminal(window, books, tmp_path, name):
    t = opened(window, books)
    keys(t, (PGDN, "Абзац 101"), (ENTER, "1-6 color"), (DOWN, "1-6 color"), ("c", "Ctrl+Z"), ("Незаконченная", "Незаконченная"))
    t.signal(name)
    t.wait_exit()
    assert the_card(tmp_path)["highlights"] == []
    t = window()
    keys(t, ("", OFFER), (ENTER, "Незаконченная"), ("t", "Ctrl+Z"), ("!", "Незаконченная!"))
    t.send(F2)
    t.wait_gone("Незаконченная!")
    close(t)
    assert the_card(tmp_path)["highlights"][0]["comment"] == "Незаконченная!"


def test_footnote(window, books):
    t = opened(window, books)
    keys(t, (PGDN, "Абзац 101"), ("f", "Рыжий зверь."), ("g", "Page"), ("u", "Абзац 101"))
    escape(t)
    t.wait_for("1 of 1")
    close(t)


@pytest.mark.parametrize("lang,title", [("en", "Library"), ("ru", "Библиотека"), ("fr", "Bibliothèque")])
@pytest.mark.parametrize("size", [(12, 40), (24, 80), (50, 200)])
def test_resizing_a_book(window, books, lang, title, size):
    t = window(books, settings={"language": lang}, rows=size[0], cols=size[1])
    t.wait_for("1", 20)
    time.sleep(0.5)
    escape(t)
    t.wait_gone("┌")
    keys(t, (ENTER, "Лиса"), (PGDN, "Абзац 1"))
    before = t.picture()
    r = random.Random(size[0])
    for _ in range(8):
        t.resize(r.randint(1, 60), r.randint(1, 200))
        time.sleep(0.03)
    t.resize(*size)
    end = time.time() + 10
    while t.text() != before and time.time() < end:
        time.sleep(0.05)
    assert t.text() == before
    escape(t)
    t.wait_for(title)
    close(t)


@pytest.mark.skipif(WINDOWS, reason="ConPTY takes no mouse from the tests")
def test_selecting_by_the_mouse(window, books, tmp_path):
    t = opened(window, books)
    keys(t, (PGDN, "Абзац 102"))
    y, line = next((y, line) for y, line in enumerate(t.picture().split("\n")) if "Абзац 102" in line)
    x = line.index("Абзац 102")
    t.send("\x1b[<0;%d;%dM" % (x + 1, y + 1))
    t.send("\x1b[<32;%d;%dM" % (x + 5, y + 1))
    t.send("\x1b[<32;%d;%dM" % (x + 9, y + 1))
    t.send("\x1b[<0;%d;%dm" % (x + 9, y + 1))
    keys(t, ("", "Words selected: 2"), ("1", "Highlighted"))
    mouse(t, 65, 5, 5)
    t.wait_gone("Абзац 102")
    escape(t)
    escape(t)
    t.wait_for("1 of 1")
    close(t)
    assert the_card(tmp_path)["highlights"][0]["parts"][0]["exact"] == "Абзац 102:"


# The colours of a highlight are seen in the terminal; with few colours there is its number in the margin.
@pytest.mark.skipif(WINDOWS, reason="TERM means nothing there")
@pytest.mark.parametrize("name,sign", [("vt100", True), ("linux", True), ("xterm-256color", False)])
def test_signs_in_the_margin(window, books, name, sign):
    t = opened(window, books, env={"TERM": name})
    keys(t, (PGDN, "Абзац 102"), (ENTER, "1-6 color"), (DOWN, "1-6"), ("4", "Highlighted"))
    line = next(line for line in t.picture().split("\n") if "Абзац 102" in line)
    assert line.strip().startswith("4") == sign


def test_export(window, books, tmp_path):
    t = opened(window, books)
    keys(t, (PGDN, "Абзац 101"), (ENTER, "1-6 color"), ("1", "Highlighted"), ("l", "1 / 1"), (F2, "Save to the file"))
    file = tmp_path / "мои заметки.md"
    keys(t, (str(file), "заметки.md"), (ENTER, "Saved"))
    assert "# Лиса" in file.read_text(encoding="utf-8")
    data = json.loads(next((tmp_path / "данные" / "books").glob("*.json")).read_text(encoding="utf-8"))
    assert data["highlights"][0]["parts"][0]["exact"] in file.read_text(encoding="utf-8")
