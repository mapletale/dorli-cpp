"""The library in a real terminal, from the first scan to closing the window."""

import json
import os
import sys
import time
import zipfile

import pytest

WINDOWS = sys.platform == "win32"
F1, F2, F4 = "\x1bOP", "\x1bOQ", "\x1bOS"
F5, F6, F8, F10 = ("\x1b[%d~" % n for n in (15, 17, 19, 21))
ENTER, ESC, TAB, UP, DOWN, RIGHT, LEFT, HOME = "\r", "\x1b", "\t", "\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D", "\x1b[H"
CTRL_A, CTRL_L, CTRL_T, ALT_B, ALT_X = "\x01", "\x0c", "\x14", "\x1bb", "\x1bx"
OFFER = "Unsaved texts"

FB2 = """<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>sf</genre>
<author><first-name>%s</first-name><last-name>%s</last-name></author><book-title>%s</book-title>
<annotation><p>О книге.</p></annotation><date>1961</date><lang>ru</lang></title-info></description>
<body><section><title><p>Глава</p></title><p>Текст %s.</p></section></body></FictionBook>"""


@pytest.fixture
def books(tmp_path):
    folder = tmp_path / "Книги мои"
    folder.mkdir()
    for name, author, title in (("a", ("Анна", "Ким"), "Альфа"), ("b", ("Лев", "Орлов"), "Бета"), ("v", ("Юрий", "Ёлкин"), "Вега")):
        (folder / (name + ".fb2")).write_text(FB2 % (*author, title, title), encoding="utf-8")
    with zipfile.ZipFile(folder / "two.zip", "w") as z:
        z.writestr("z.fb2", FB2 % ("Zoë", "Brontë", "Zeta", "Zeta"))
    (folder / "bad.epub").write_bytes(b"PK\x03\x04")
    return folder


@pytest.fixture
def window(start, tmp_path):
    def run(*args, settings=None, env=None, **kw):
        data = tmp_path / "данные"
        if settings is not None:
            data.mkdir(exist_ok=True)
            (data / "settings.json").write_text(json.dumps(settings), encoding="utf-8")
        more = {"DORLI_DATA": str(data), "COLORTERM": "", "NO_COLOR": "", **(env or {})}
        return start(*args, env=more, **kw)
    return run


def scanned(window, books, **kw):
    t = window(books, **kw)
    t.wait_for("New books: 4")
    t.send(ENTER)
    t.wait_for("bad.epub")
    escape(t)
    t.wait_gone("bad.epub")
    t.wait_for("1 of 4")
    return t


def escape(t):
    """Esc and a key sent right after it are one key with Alt."""
    t.send(ESC)
    time.sleep(0.2)


def keys(t, *pairs):
    """Every key is sent after the answer to the one before it is on the screen."""
    for key, answer in pairs:
        if key == ESC:
            escape(t)
        else:
            t.send(key)
        t.wait_for(answer)


def close(t):
    t.send(ALT_X)
    t.wait_exit()


def cards(tmp_path):
    out = {}
    for f in (tmp_path / "данные" / "books").glob("*.json"):
        card = json.loads(f.read_text(encoding="utf-8"))
        out[card["meta"]["title"]] = card
    return out


def test_first_scan_through_the_windows(window, books):
    t = window(env={"HOME": str(books.parent), "USERPROFILE": str(books.parent)})
    t.wait_for("The library is empty")
    keys(t, (F2, "choose this folder"), (str(books), "Книги мои  │"), (ENTER, "Name:   "))
    keys(t, (ENTER, "Take text files too"), ("y", "Scanning finished"), ("", "New books: 4"), (ENTER, "bad.epub"))
    escape(t)
    t.wait_gone("bad.epub")
    close(t)


def test_filter_card_status_and_restart(window, books, tmp_path):
    t = scanned(window, books)
    keys(t, ("бет", "1 of 1"), (F4, "Book card"), (ENTER, "Title:"), ("Моя бета", "Моя бета"), (ENTER, "* Title"),
         (ESC, "Filter: бет"), (ESC, "of 4"), (F6, "On hold"))
    t.send(DOWN + DOWN + DOWN + ENTER)
    t.wait_gone("┌")
    close(t)
    assert cards(tmp_path)["Бета"]["edits"] == {"title": "Моя бета"}
    assert cards(tmp_path)["Бета"]["status"] == "paused"
    t = window()
    t.wait_for("Моя бета")
    t.wait_for("On hold")
    close(t)


def test_marked_books_are_removed_and_come_back(window, books, tmp_path):
    t = scanned(window, books)
    keys(t, (CTRL_A, "Marked: 4"), (CTRL_T, "Type a new tag"), ("к чтению", "к чтению"), (ENTER, "√"))
    escape(t)
    t.wait_gone("Type a new tag")
    escape(t)
    t.wait_gone("┌")
    assert all(card["tags"] == ["к чтению"] for card in cards(tmp_path).values())
    escape(t)
    t.wait_gone("Marked")
    keys(t, ("бета", "1 of 1"), (F8, "The file stays on the disk"), ("y", "0 of 0"), (ESC, "of 3"))
    assert (books / "b.fb2").exists()
    keys(t, ("\x1bl", "Removed books"), ("r", "Бета"), (ENTER, "of 4"))
    close(t)


def test_virtual_library(window, books, tmp_path):
    t = scanned(window, books, rows=36, cols=150)
    t.wait_for("- Virtual libraries")
    t.wait_for("Open the card")
    keys(t, ("альфа", "1 of 1"), (CTRL_T, "Type a new tag"), ("sf", "sf  "), (ENTER, "√"))
    escape(t)
    escape(t)
    t.wait_gone("┌")
    keys(t, (ESC, "of 4"), (CTRL_L, "New from tags"), (DOWN + ENTER, "Books with any of the tags"), ("sf", "sf  "), (ENTER, "√"))
    escape(t)
    escape(t)
    t.wait_for('tag:"=sf"')
    keys(t, (ENTER, "1 of 1"))
    close(t)
    t = window()
    t.wait_for("1 of 1")
    assert "- Virtual libraries" not in t.text()        # 80 columns: the panel comes by Tab
    keys(t, (TAB, "- Virtual libraries"), (HOME + DOWN + ENTER, "of 4"))
    close(t)


@pytest.mark.parametrize("lang,title", [("en", "Library"), ("ru", "Библиотека"), ("fr", "Bibliothèque")])
@pytest.mark.parametrize("size", [(24, 80), (12, 40), (6, 24), (50, 200)])
def test_every_language_and_size(window, books, lang, title, size):
    t = window(books, settings={"language": lang}, rows=size[0], cols=size[1])
    t.wait_for("4", 20)
    for key in (ENTER, ESC, F10, RIGHT, RIGHT, RIGHT, RIGHT, ESC, F1, ESC, F4, DOWN, ESC, F5, ESC, F6, ESC, CTRL_T, ESC, CTRL_L, ESC):
        t.send(key)
        time.sleep(0.12)
        assert t.alive()
    t.wait_for(title)
    t.wait_gone("┌")
    close(t)


# The terminal parser of the tests keeps no colours of ConPTY's own redrawing apart, so cells are looked at elsewhere.
@pytest.mark.skipif(WINDOWS, reason="TERM means nothing there")
@pytest.mark.parametrize("name", ["xterm", "vt100", "linux", "screen-256color", "tmux-256color"])
@pytest.mark.parametrize("theme", ["modern", "lexicon", "light", "terminal"])
def test_terminal_types_and_themes(window, books, name, theme):
    t = scanned(window, books, settings={"theme": theme}, env={"TERM": name})
    keys(t, (F4, "Book card"), (ESC, "of 4"), (F10, "Scan folders"))
    escape(t)
    t.wait_gone("Scan folders")
    if theme != "terminal" and name != "vt100":
        with t.lock:
            holes = [(x, y) for y in range(24) for x in range(80)
                     if t.screen.buffer[y][x].bg == "default" and not t.screen.buffer[y][x].reverse]
        assert not holes, t.text()
    close(t)


def test_no_colors(window, books):
    t = scanned(window, books, env={"NO_COLOR": "1"})
    if not WINDOWS:
        assert b"\x1b[38;" not in t.raw and b"\x1b[48;" not in t.raw
    close(t)


def test_resizing_while_a_text_is_typed(window, books, tmp_path):
    t = scanned(window, books)
    keys(t, (ALT_B, "Comment"), ("b", "F2"))
    text = ""
    for n, (rows, cols) in enumerate([(10, 40), (50, 200), (3, 12), (1, 1), (24, 80), (6, 24), (30, 100)]):
        t.resize(rows, cols)
        word = "слово%d " % n
        t.send(word)
        text += word
        time.sleep(0.2)
        assert t.alive()
    t.wait_for("слово6")
    t.send(F2)
    t.wait_gone("слово6")
    close(t)
    assert text.strip() in [card["note"].strip() for card in cards(tmp_path).values()]


@pytest.mark.skipif(WINDOWS, reason="there are no signals")
@pytest.mark.parametrize("name", ["SIGHUP", "SIGTERM"])
def test_a_comment_outlives_the_terminal(window, books, tmp_path, name):
    t = scanned(window, books)
    keys(t, (ALT_B, "Comment"), ("b", "F2"), ("Незаконченная мысль", "мысль"))
    t.signal(name)
    t.wait_exit()
    assert all(card["note"] == "" for card in cards(tmp_path).values())
    t = window()
    keys(t, ("", OFFER), (ENTER, "Незаконченная мысль"), ("t", "F2"), ("!", "мысль!"))
    t.send(F2)
    t.wait_gone("мысль!")
    close(t)
    assert "Незаконченная мысль!" in [card["note"] for card in cards(tmp_path).values()]


def test_the_program_is_killed_while_a_comment_is_typed(window, books, tmp_path):
    t = scanned(window, books)
    keys(t, (ALT_B, "Comment"), ("b", "F2"), ("Незаконченная мысль", "мысль"))
    t.wait_draft(tmp_path / "данные")
    t.kill()
    t = window()
    keys(t, ("", OFFER), ("", "Незаконченная мысль"))


def test_it_is_told_at_once_that_no_draft_is_kept(window, books, tmp_path):
    t = scanned(window, books)
    drafts = tmp_path / "данные" / "drafts"
    if drafts.exists():
        drafts.rmdir()
    drafts.write_text("in the way", encoding="utf-8")
    keys(t, (ALT_B, "Comment"), ("b", "F2"), ("Важная мысль", "мысль"), ("", "No draft is kept"))       # no key is needed
    drafts.unlink()
    keys(t, ("!", "мысль!"), ("", "F2 - save"))
    t.send(F2)
    t.wait_gone("мысль!")
    close(t)
    assert "Важная мысль!" in [card["note"] for card in cards(tmp_path).values()]


def test_the_second_window_says_that_the_library_is_open(window, books):
    t = scanned(window, books)
    second = window()
    second.wait_for("already open")
    close(t)


def mouse(t, button, x, y):
    t.send("\x1b[<%d;%d;%dM\x1b[<%d;%d;%dm" % (button, x + 1, y + 1, button, x + 1, y + 1))


@pytest.mark.skipif(WINDOWS, reason="ConPTY takes no mouse from the tests")
def test_mouse(window, books):
    t = scanned(window, books, rows=36, cols=150)

    def place(text):
        for y, line in enumerate(t.picture().split("\n")):
            if text in line:
                return line.index(text), y
        raise AssertionError(text + "\n" + t.text())

    mouse(t, 0, *place("Бета"))
    t.wait_for("Лев Орлов - Бета")
    mouse(t, 0, *place("[ Open the card"))
    t.wait_for("Book card")
    mouse(t, 0, *place("1961"))
    t.wait_for("year:1961")
    escape(t)
    t.wait_gone("Filter")
    mouse(t, 0, *place("Help"))
    t.wait_for("About")
    close_by_esc = place("About")
    mouse(t, 0, *close_by_esc)
    t.wait_for("dorli-cpp 0")
    escape(t)
    t.wait_gone("┌")
    close(t)
    assert t.raw.rstrip().endswith((b"l", b"h", b"m")) and b"\x1b[?1000l" in t.raw or b"\x1b[?1002l" in t.raw


@pytest.mark.skipif(WINDOWS or not hasattr(os, "geteuid"), reason="folders are not closed to the user there")
def test_library_folder_cannot_be_made(window, tmp_path):
    (tmp_path / "file").write_text("x")
    t = window(env={"DORLI_DATA": str(tmp_path / "file" / "data")})
    end = time.time() + 5
    while t.alive() and time.time() < end:
        time.sleep(0.02)
    assert not t.alive()
    assert "dorli:" in t.text()
