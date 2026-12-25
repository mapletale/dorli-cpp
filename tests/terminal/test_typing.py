"""Typing in a real terminal: what was typed is on the screen and in the saved file, letter for letter."""

import os
import subprocess
import sys
import time

import pytest

WINDOWS = sys.platform == "win32"
F2, F6, ESC, ENTER = "\x1bOQ", "\x1b[17~", "\x1b", "\r"
LOWER = "абвгдеёжзийклмнопрстуфхцчшщъыьэюя"
READY = "Last: none"


@pytest.fixture
def opened(start, tmp_path):
    """The window for trying the keyboard, and a function that saves its text and returns it."""
    file = tmp_path / "текст.txt"
    t = start("--input-test", file)
    t.wait_for(READY)

    def saved():
        t.send(F2)
        t.wait_exit()
        line, _sep, note = file.read_bytes().decode("utf-8").partition("\n")
        return line, note
    return t, saved


def type_slowly(t, text):
    """One key after another, as a person does it."""
    for ch in text:
        t.send(ch)
        time.sleep(0.01)


@pytest.mark.parametrize("text", [LOWER, LOWER.upper(), "Їжак, ґанок, єнот; әіңғүұқөһ", "naïve façade Straße"])
def test_letters(opened, text):
    t, saved = opened
    type_slowly(t, text)
    t.wait_for(text)
    assert saved()[1] == text


@pytest.mark.parametrize("text", ["漢字かな한글", "🙂🚀", "и\u0306 е\u0308 e\u0301"])
def test_wide_and_joined_characters(opened, text):
    t, saved = opened
    type_slowly(t, text + "ж")
    t.wait_for("Last: Character ж")
    assert saved()[1] == text + "ж"


def test_backspace_takes_a_whole_character(opened):
    t, saved = opened
    type_slowly(t, "аи\u0306")
    time.sleep(0.2)
    t.key("\x7f", "Key Backspace")
    assert saved()[1] == "а"


def test_a_paste_with_lines_presses_no_keys(opened):
    t, saved = opened
    text = "первая строка вставки\nвторая строка\n\nчетвёртая, последняя"
    t.send("\x1b[200~" + text.replace("\n", "\r") + "\x1b[201~")
    t.wait_for("Last: Paste")
    t.wait_for("четвёртая")
    assert saved()[1] == text


def test_a_large_paste(opened):
    t, saved = opened
    text = "".join("%04d Съешь ещё этих мягких французских булок\n" % i for i in range(1500))
    t.send("\x1b[200~" + text.replace("\n", "\r") + "\x1b[201~")
    t.wait_for("1499 Съешь", timeout=60)
    assert saved()[1] == text


def test_undo_and_redo(opened):
    t, saved = opened
    type_slowly(t, "раз два")
    t.wait_for("раз два")
    t.key("\x1a", "Key C-z")
    t.key("\x1a", "Key C-z")
    t.key("\x19", "Key C-y")
    assert saved()[1] == "раз "


def test_keys(opened):
    t, _saved = opened
    for keys, name in [("\x1b[A", "Up"), ("\x1b[3~", "Del"), ("\x1b[1;5D", "C-Left"), ("\x1b[15~", "F5"),
                       ("\x1bx", "M-x"), ("\x13", "C-s"), ("\t", "Tab"), (ENTER, "Enter")]:
        t.key(keys, "Key " + name)
    t.send(ESC)
    t.wait_exit()


def test_the_field_of_one_line_scrolls(opened):
    t, saved = opened
    t.key(F6, "Key F6")
    text = "Очень длинное название книги, которое никак не помещается в одну строку на экране терминала"
    type_slowly(t, text)
    t.wait_for("на экране терминала")
    assert "Очень" not in t.text()
    assert saved()[0] == text


def test_a_window_of_any_size(opened):
    t, saved = opened
    type_slowly(t, "Привет")
    for rows, cols in [(1, 1), (3, 7), (5, 200), (60, 30), (24, 80)]:
        t.resize(rows, cols)
        time.sleep(0.15)
        assert t.alive()
    t.wait_for("Привет")
    t.wait_for("F2 save and exit")
    assert saved()[1] == "Привет"


@pytest.mark.skipif(WINDOWS, reason="ConPTY takes whole characters only")
def test_a_letter_that_comes_in_two_pieces(opened):
    t, saved = opened
    for byte in "Ёж🙂".encode("utf-8"):
        t.send(bytes([byte]))
        time.sleep(0.12)        # longer than the wait for a single Esc
    t.wait_for("Ёж")
    assert saved()[1] == "Ёж🙂"


@pytest.mark.skipif(WINDOWS, reason="there are no signals")
@pytest.mark.parametrize("name", ["SIGHUP", "SIGTERM"])
def test_a_closed_terminal_ends_the_program_properly(opened, name):
    t, _saved = opened
    t.signal(name)
    t.wait_exit()
    assert t.raw.endswith(b"\x1b[?1049l")


def test_without_a_terminal():
    done = subprocess.run([os.environ["DORLI"], "--input-test", "x"], stdin=subprocess.DEVNULL, capture_output=True)
    assert done.returncode == 1 and b"a terminal is required" in done.stderr


def test_version():
    done = subprocess.run([os.environ["DORLI"], "--version"], capture_output=True, check=True)
    assert done.stdout.startswith(b"dorli-cpp 0.")
