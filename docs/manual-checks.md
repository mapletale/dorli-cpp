# Checks by hand before a release

The tests cannot see fonts, the keyboard layouts of a system, its input methods and its clipboard. Go through this list
in every terminal of the table, with the archive of the release, not with a program built on the same computer.

| System | Terminals |
| --- | --- |
| Windows | Windows Terminal, and the old console: `conhost.exe dorli.exe` |
| macOS | Terminal.app, iTerm2 |
| Linux | GNOME Terminal or Konsole, the same inside `tmux`, and through `ssh` from another computer |

Use a library of its own, so that nothing happens to yours: set `DORLI_DATA` to an empty folder.

## Typing

Start `dorli --input-test text.txt`.

- [ ] Type `Съешь ещё этих мягких французских булок, да выпей чаю` in the Russian layout, in both cases. Every letter is there.
- [ ] Type letters of your other layouts, and a letter with a dead key, such as `é`.
- [ ] Insert an emoji from the panel of the system: Win+. in Windows, Ctrl+Cmd+Space in macOS, Ctrl+. in GNOME.
      One Backspace takes away the whole emoji, also one with a skin tone or a flag.
- [ ] If you have one, type with an input method (Chinese, Japanese). The text comes when it is confirmed.
- [ ] Copy a few lines with Cyrillic from another program and paste them with the keys of the terminal and with Ctrl+V.
      All the lines are there, and nothing was pressed or saved by the ends of the lines.
- [ ] Ctrl+Z takes back everything, Ctrl+Y brings it again. F2 saves; the file has the same text.

## The library

Start `dorli` with a folder of real books.

- [ ] The frames have no gaps, the columns are straight, Cyrillic and emoji in titles do not move them.
- [ ] Every theme can be read (View, Color theme), on a dark and on a light background of the terminal.
- [ ] F1 to F10 work. If the terminal keeps some of them for itself, Alt with a letter opens the menus.
- [ ] Letter commands work in the Russian layout: in a book, `о` does the same as `J` (justified lines), `и` the same as `B`.
- [ ] The mouse: a click chooses, a double click opens, the wheel scrolls. With Shift the terminal selects text as usual.
- [ ] Make the window tiny, then very wide, while a comment is typed. The text stays and the picture is whole.
- [ ] In a book: turn pages, select a sentence with Shift and the arrows, highlight it, write a comment, copy it and paste
      it into another program.
- [ ] A cover (F5 in the card) opens in a program for pictures.

## Nothing is lost

- [ ] Write a long comment and close the window of the terminal with the mouse, without saving. The next start offers the text.
- [ ] The same, but end the program with the task manager or `kill -9`. At most the last second is missing.
- [ ] The same through `ssh`: break the connection.
- [ ] Library, Back up the library, with the books; then Bring cards in with an empty `DORLI_DATA`. Notes, places and books are there.
- [ ] Take over a copy of your library of Dornix Library, and open some books with notes in both programs: the same words are
      highlighted.

After leaving, the terminal is as before: the cursor is visible, the mouse selects text, the old text is on the screen.

Write down the terminal, its version and what you saw if something is not right.
