"""Backups, cards from another library and the command line, with the program itself."""

import json
import os
import random
import subprocess
import time
import zipfile

import pytest
from test_windows import ALT_X, DOWN, ENTER, F10, HOME, books, cards, close, keys, window  # noqa: F401

PROGRAM = os.path.abspath(os.environ["DORLI"])


@pytest.fixture
def dorli(tmp_path):
    def run(*args, data="данные", status=0):
        done = subprocess.run([PROGRAM, *map(str, args)], env={**os.environ, "DORLI_DATA": str(tmp_path / data)},
                              capture_output=True, timeout=60)
        assert done.returncode == status, (done.stdout, done.stderr)
        return (done.stdout + done.stderr).decode("utf-8")
    return run


def written(folder):
    return {p.relative_to(folder).as_posix(): p.read_bytes() for d in ("books", "removed") for p in (folder / d).glob("*.json")}


def as_json(a, b):
    return [{k: json.loads(v) for k, v in written(x).items()} for x in (a, b)]


def edit(folder, title, **values):
    for f in (folder / "books").glob("*.json"):
        card = json.loads(f.read_text(encoding="utf-8"))
        if card["meta"]["title"] == title:
            card.update(values)
            f.write_text(json.dumps(card, ensure_ascii=False), encoding="utf-8")


def type_name(t, file):
    """Enter right after it would be a part of a paste in Windows, and a paste never presses Enter."""
    t.send(str(file))
    t.wait_for(file.name)
    t.picture()


def test_the_command_line(dorli, books, tmp_path):
    assert dorli("--version").startswith("dorli-cpp ")
    assert "--restore" in dorli("--help")
    dorli("--restore", status=2)
    dorli("--nonsense", status=2)
    assert "New: 4" in dorli("--scan", books, status=1)         # bad.epub is a problem
    edit(tmp_path / "данные", "Бета", note="Ёж и «ёлка»", tags=["ё"])
    assert dorli("--find", "note:ёлка").splitlines() == ["Лев Орлов - Бета"]
    file = tmp_path / "копия карточек.zip"
    assert "Books: 4" in dorli("--backup", file)
    with zipfile.ZipFile(file) as z:
        assert z.testzip() is None
        head = json.loads(z.read("dorlib-backup.json"))
        assert (head["dorlib_backup"], head["books"], head["with_files"]) == (1, 4, False)

    assert "New: 4" in dorli("--import", file, data="new")
    ours, theirs = as_json(tmp_path / "new", tmp_path / "данные")
    assert ours == theirs
    out = dorli("--import", tmp_path / "данные", data="new")
    assert "New: 0" in out and "the same: 4" in out
    edit(tmp_path / "new", "Бета", note="другая")
    assert "The library as it was: " in dorli("--restore", file, data="new")
    assert written(tmp_path / "new") == written(tmp_path / "данные")
    assert "no library in this folder" in dorli("--import", books, status=1)
    assert "not a backup" in dorli("--import", books / "two.zip", status=1)
    assert "dorli: " in dorli("--import", tmp_path / "нет", status=1)
    assert len(written(tmp_path / "данные")) == 4


def test_the_library_of_the_python_version_is_found(window, dorli, books, tmp_path):
    dorli("--scan", books, data="python", status=1)
    edit(tmp_path / "python", "Вега", note="Из Python", status="finished")
    before = written(tmp_path / "python")
    t = window(env={"DORLIB_DATA": str(tmp_path / "python")}, cols=100)
    t.wait_for("take the cards of Dornix Library")
    keys(t, (F10, "Scan folders"), ("c", "Dornix Library on this computer"), (ENTER, "Add these cards to the library?"),
         (ENTER, "New books: 4"), (ENTER, "1 of 4"), ("Вега", "1 of 1"))
    close(t)
    assert cards(tmp_path)["Вега"]["note"] == "Из Python"
    assert written(tmp_path / "python") == before


def test_backup_and_restore_in_the_windows(window, dorli, books, tmp_path):
    dorli("--scan", books, status=1)
    file = tmp_path / "saved.zip"
    t = window(cols=100)
    keys(t, ("", "1 of 4"), (F10, "Scan folders"), ("b", "With the books"), ("b", "Save to the file:"))
    type_name(t, file)
    keys(t, (ENTER, "ready and checked"), (ENTER, "1 of 4"))
    assert not (tmp_path / "saved.zip.part").exists()
    edit(tmp_path / "данные", "Альфа", note="позже")
    keys(t, (F10, "Scan folders"), ("c", "A backup: a ZIP file"), (HOME, "A folder with"))
    if "Dornix Library on this computer" in t.text():
        t.send(DOWN)
    keys(t, (ENTER, "Name:"))
    type_name(t, file)
    keys(t, (ENTER, "replace the library"), ("r", "Replace the library?"), ("y", "The library as it was"), (ENTER, "1 of 4"))
    close(t)
    assert cards(tmp_path)["Альфа"]["note"] == ""
    with zipfile.ZipFile(next((tmp_path / "данные" / "backups").iterdir())) as z:
        assert "позже" in "".join(z.read(n).decode("utf-8") for n in z.namelist())


def test_a_restore_is_killed_at_any_moment(dorli, books, tmp_path):
    dorli("--scan", books, status=1)
    data = tmp_path / "данные"
    one = next((data / "books").glob("*.json")).read_text(encoding="utf-8")
    card = json.loads(one)
    for n in range(300):
        card["id"], card["note"] = "%032x" % n, "новая %d" % n
        card["files"][0]["sha256"] = "%064x" % n
        (tmp_path / "many" / "books").mkdir(parents=True, exist_ok=True)
        (tmp_path / "many" / "books" / (card["id"] + ".json")).write_text(json.dumps(card), encoding="utf-8")
    (tmp_path / "many" / "library.json").write_text('{"format": 1, "folders": []}', encoding="utf-8")
    env = {**os.environ, "DORLI_DATA": str(data)}
    old = written(data)
    started = time.monotonic()
    dorli("--restore", tmp_path / "many")
    whole = time.monotonic() - started
    new = written(data)
    assert (len(old), len(new)) == (4, 300)
    (tmp_path / "old" / "books").mkdir(parents=True)
    for name, text in old.items():
        (tmp_path / "old" / name).write_bytes(text)
    (tmp_path / "old" / "library.json").write_text('{"format": 1, "folders": []}', encoding="utf-8")
    seen = set()
    for n in range(12):
        dorli("--restore", tmp_path / "old")
        p = subprocess.Popen([PROGRAM, "--restore", str(tmp_path / "many")], env=env, stdout=subprocess.DEVNULL)
        time.sleep(random.Random(n).uniform(0, whole))
        p.kill()
        p.wait()
        found = dorli("--find", "").splitlines()
        assert written(data) in (old, new)
        assert len(found) == len(written(data))
        seen.add(len(found))
    assert seen


def test_the_books_move_to_another_computer(dorli, books, tmp_path):
    dorli("--scan", books, status=1)
    file = tmp_path / "вся библиотека.zip"
    dorli("--backup-all", status=2)
    assert "Files of books: 4" in dorli("--backup-all", file)
    with zipfile.ZipFile(file) as z:
        assert z.testzip() is None
    before = {p.read_bytes() for p in books.rglob("*") if p.is_file()}
    books.rename(tmp_path / "gone")
    assert "Files of books: 4" in dorli("--restore", file, data="другая")
    copies = [p.read_bytes() for p in (tmp_path / "другая" / "files").rglob("*") if p.is_file()]
    assert len(copies) >= 4
    assert dorli("--find", "missing:yes", data="другая") == ""
    assert sum(c in before for c in copies) >= 1
    assert "Files of books" not in dorli("--import", file, data="другая")


@pytest.mark.skipif(not os.path.exists("/dev/full"), reason="there is no such device")
def test_a_full_disk_is_not_a_success(dorli, books, tmp_path):
    dorli("--scan", books, status=1)
    env = {**os.environ, "DORLI_DATA": str(tmp_path / "данные")}
    with open("/dev/full", "wb") as full:
        for args in (["--find", ""], ["--help"], ["--version"]):
            p = subprocess.run([PROGRAM, *args], env=env, stdout=full, stderr=subprocess.PIPE)
            assert p.returncode == 1 and b"could be written" in p.stderr
