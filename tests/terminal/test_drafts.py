"""What was typed comes back after the terminal is closed or the program is killed."""

import json
import random
import sys
import time

import pytest

WINDOWS = sys.platform == "win32"
F2, ENTER, ESC, DEL = "\x1bOQ", "\r", "\x1b", "\x1b[3~"
OFFER = "A text that was not saved"


@pytest.fixture
def open_window(start, tmp_path):
    def run():
        return start("--input-test", tmp_path / "заметка.txt", env={"DORLI_DATA": str(tmp_path / "данные")})
    return run


def drafts(tmp_path):
    return [json.loads(f.read_text(encoding="utf-8"))["text"] for f in (tmp_path / "данные" / "drafts").glob("*.json")]


def kill(t):
    if WINDOWS:
        t.process.terminate(force=True)
    else:
        t.signal("SIGKILL")
    end = time.time() + 5
    while t.alive() and time.time() < end:
        time.sleep(0.02)


def test_killed_while_typing(open_window, tmp_path):
    t = open_window()
    t.wait_for("Last: none")
    t.send("Очень важный комментарий")
    t.wait_for("комментарий")
    time.sleep(1.6)
    kill(t)
    t = open_window()
    t.wait_for(OFFER)
    t.wait_for("Очень важный комментарий")
    t.send(ENTER)
    t.wait_for("Last: none")
    t.send(", и ещё")
    t.wait_for("и ещё")
    t.send(F2)
    t.wait_exit()
    assert (tmp_path / "заметка.txt").read_text(encoding="utf-8") == "\nОчень важный комментарий, и ещё"
    assert drafts(tmp_path) == []


@pytest.mark.skipif(WINDOWS, reason="there are no signals")
def test_nothing_is_lost_when_the_terminal_is_closed(open_window, tmp_path):
    t = open_window()
    t.wait_for("Last: none")
    t.send("Последнее слово")
    t.signal("SIGHUP")          # at once, long before a second has passed
    t.wait_exit()
    assert drafts(tmp_path) == ["Последнее слово"]


def test_a_draft_can_be_left_or_deleted(open_window, tmp_path):
    t = open_window()
    t.wait_for("Last: none")
    t.send("текст")
    t.wait_for("текст")
    t.send(ESC)
    t.wait_exit()
    for key, left in ((ESC, ["текст"]), (DEL, [])):
        t = open_window()
        t.wait_for(OFFER)
        t.send(key)
        t.wait_for("Last: none")
        assert drafts(tmp_path) == left
        t.send(ESC)
        t.wait_exit()


@pytest.mark.parametrize("seed", range(6))
def test_killed_at_any_moment(open_window, tmp_path, seed):
    """However the program ends, no more than the last second or so of the typing is lost."""
    pause = random.Random(seed)
    t = open_window()
    t.wait_for("Last: none")
    typed = []
    end = time.time() + 1.5 + pause.random() * 1.5
    while time.time() < end:
        typed.append((time.time(), "%d ёж " % len(typed)))
        t.send(typed[-1][1])
        time.sleep(0.02)
    killed = time.time()
    kill(t)
    whole = "".join(text for _when, text in typed)
    old = "".join(text for when, text in typed if when < killed - 1.4)
    found = drafts(tmp_path)
    assert len(found) == 1 and whole.startswith(found[0]) and len(found[0]) >= len(old)
