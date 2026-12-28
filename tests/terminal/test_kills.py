"""The program is killed again and again in the middle of anything: the library stays whole and opens every time.

DORLI_KILLS=500 is a long run by hand.
"""

import json
import os
import random
import time

import pytest

from test_windows import ALT_X, ENTER, ESC, WINDOWS, books, window  # noqa: F401

KEYS = ["\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D", "\x1b[H", "\x1b[F", "\x1b[5~", "\x1b[6~", "\t", "\x1b[Z", "\x1b[2~", "\x7f", "\x1bOP", "\x1bOQ",
        "\x1bOS", "\x1b[15~", "\x1b[17~", "\x1b[18~", "\x1b[20~", "\x1b[21~", "\x01", "\x14", "\x0c", "\x02", "\x05", "\x1a", "\x19", "\x0e", "\x10",
        "\x1bl", "\x1bb", "\x1bi", "\x1bv", "\x1b[1;2B", "\x1b[1;2C", ENTER, ENTER, ENTER, ENTER, ESC, ESC, ESC]
TEXTS = ["лиса", "альфа", "b", "c", "l", "n", "f", "y", "2", " ", "漢", "ещё одна мысль", "море; ночь", "\x1b[200~вставка\rстрока\x1b[201~"]
ROUNDS = int(os.environ.get("DORLI_KILLS", "12"))


def fence(data):
    """The keys may choose any folder of this computer: its books are never offered for deletion."""
    file = data / "library.json"
    library = json.loads(file.read_text(encoding="utf-8")) if file.exists() else {"format": 1, "folders": []}
    file.parent.mkdir(exist_ok=True)
    file.write_text(json.dumps(dict(library, copy_books=False, keep_originals=True)), encoding="utf-8")


def the_library(data):
    """The cards, all of which can be read."""
    out = {}
    for folder in ("books", "removed"):
        for f in (data / folder).glob("*.json"):
            card = json.loads(f.read_text(encoding="utf-8"))
            assert card["id"] == f.stem and card["files"], f
            out[card["id"]] = card
    for name in ("library.json", "settings.json"):
        if (data / name).exists():
            json.loads((data / name).read_text(encoding="utf-8"))
    for f in (data / "drafts").glob("*.json"):
        json.loads(f.read_text(encoding="utf-8"))
    assert not (data / "errors.log").exists(), (data / "errors.log").read_text(encoding="utf-8")
    return out


@pytest.mark.parametrize("seed", range(3))
def test_killed_in_the_middle_of_anything(window, books, tmp_path, seed):  # noqa: F811
    rng = random.Random(seed)
    data = tmp_path / "данные"
    before = {f: f.read_bytes() for f in books.iterdir()}
    known = set()
    home = {"HOME": str(tmp_path), "USERPROFILE": str(tmp_path)}      # what the program saves by itself goes there
    for n in range(ROUNDS):
        fence(data)
        t = window(*([books] if n < 3 or rng.random() < 0.2 else []), rows=rng.choice((24, 40)), cols=rng.choice((80, 150)), env=home)
        if known:                       # it opens: the list, or the offer of the texts that were not saved
            end = time.time() + 20
            while not any(s in t.text() for s in (" of ", "Unsaved texts", "New books")):
                assert t.alive() and time.time() < end, "seed %d, round %d:\n%s" % (seed, n, t.text())
                time.sleep(0.02)
        end = time.time() + rng.uniform(0, 3)
        while time.time() < end and t.alive():
            try:
                t.send(rng.choice(KEYS) if rng.random() < 0.7 else rng.choice(TEXTS))
            except (OSError, EOFError):
                break                   # it was closed from the menu
            time.sleep(rng.choice((0, 0.01, 0.05, 0.2)))
        if t.alive():
            if WINDOWS or rng.random() < 0.8:
                t.kill()
            else:
                t.signal(rng.choice(("SIGHUP", "SIGTERM")))
                t.wait_exit(20)
        now = the_library(data)
        assert known <= set(now), "seed %d, round %d: a card is lost" % (seed, n)
        known = set(now)
        for f, content in before.items():
            assert f.read_bytes() == content if f.exists() else f.suffix != ".epub"
    # What was left behind does not stay for good.
    t = window(books, env=home)
    t.wait_for(" of ", 20)
    for _ in range(8):
        t.send(ESC)
        time.sleep(0.2)
    t.send(ALT_X)
    t.wait_exit(20)
    assert known <= set(the_library(data))
    assert not [f for f in data.rglob("*") if f.name.endswith((".part", ".tmp"))]
