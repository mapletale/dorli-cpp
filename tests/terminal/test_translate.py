"""Dictionaries and the answers of an AI in a real terminal."""

import hashlib
import json

from test_reading import opened, the_card
from test_windows import DOWN, ENTER, close, escape, keys, window  # noqa: F401
from test_reading import books  # noqa: F401

LIBRARY_MENU, CTRL_P = "\x1bl", "\x10"


def test_a_dictionary_and_a_word(window, books, tmp_path):  # noqa: F811
    (tmp_path / "rus-eng.dsl").write_text('#NAME "Мой словарь"\n#INDEX_LANGUAGE "Russian"\n#CONTENTS_LANGUAGE "English"\n\n'
                                          "лиса\n\t1) fox\nдом\n\thouse\nабзац\n\t[b]paragraph[/b]\n", encoding="utf-8")
    t = opened(window, books)
    keys(t, ("\x1b[6~", "Абзац 101"), (ENTER, "1-6 color"), ("t", "There are no dictionaries"))
    escape(t)
    escape(t)
    t.wait_for("Page")
    escape(t)
    t.wait_for("1 of 1")
    keys(t, (LIBRARY_MENU, "Dictionaries..."), ("d", "FreeDict"), (DOWN, "FreeDict"), (ENTER, "Name"))
    path = str(tmp_path / "rus-eng.dsl")
    keys(t, (path, "rus-eng.dsl"), (ENTER, "Мой словарь"))
    t.wait_for("The dictionary is added")
    keys(t, (ENTER, "Русский - English"))
    escape(t)
    t.wait_for("1 of 1")
    keys(t, (ENTER, "Page"), ("t", "Word"), ("лису", "лису"), (ENTER, "fox"))
    escape(t)
    t.wait_for("Page")
    escape(t)
    t.wait_for("1 of 1")
    close(t)


def test_an_answer_of_an_ai_is_pasted(window, books, tmp_path):  # noqa: F811
    t = opened(window, books)
    escape(t)
    t.wait_for("1 of 1")
    keys(t, (CTRL_P, "1. Paste it into any AI chat."))
    answer = {"id": hashlib.sha256(the_card(tmp_path)["id"].encode()).hexdigest()[:8], "knowledge": "good", "score": 8, "fame": 2,
              "verdict": "Тёплая книга о лисе: 狐 🦊.", "tags": ["лес"]}
    text = "Вот ответ:\n```json\n" + json.dumps(answer, ensure_ascii=False, indent=2) + "\n```\n"
    t.send("\x1b[200~" + text.replace("\n", "\r") + "\x1b[201~")
    t.wait_for("Score: 8 of 10")
    keys(t, (ENTER, "Save the marked fields"), (ENTER, "Changed cards: 1"))
    close(t)
    card = the_card(tmp_path)
    assert card["assessment"]["score"] == 8 and card["assessment"]["verdict"] == answer["verdict"]
    assert card["tags"] == ["лес"]
