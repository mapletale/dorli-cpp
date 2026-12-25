#!/bin/sh
# Does the released program work on a system where nothing was installed for it?
#
#     sh tests/clean/check.sh PATH/TO/dorli-cpp
set -eu

dorli=$1
folder=$(mktemp -d)
trap 'rm -rf "$folder"' EXIT
export DORLI_DATA="$folder/data"

expect() {      # expect TEXT COMMAND...
    text=$1
    shift
    out=$("$@" 2>&1) || { printf 'failed: %s\n%s\n' "$*" "$out"; exit 1; }
    case $out in
        *"$text"*) printf 'ok: %s\n' "$text" ;;
        *) printf 'no "%s" from %s:\n%s\n' "$text" "$*" "$out"; exit 1 ;;
    esac
}

# Only the libraries of the system itself.
case $(uname -s) in
    Linux)
        others=$(ldd "$dorli" | grep -Ev 'linux-vdso|ld-linux|lib(c|m|pthread|dl|rt)\.so' || true) ;;
    Darwin)
        others=$(otool -L "$dorli" | tail -n +2 | grep -Ev '^[[:space:]]+(/usr/lib/|/System/)' || true)
        otool -l "$dorli" | grep -q 'minos 13.0' || { echo 'it is not made for macOS 13'; exit 1; } ;;
    *)
        others=
        if command -v objdump > /dev/null; then     # the runtime of the compiler has to be inside
            others=$(objdump -p "$dorli" | grep 'DLL Name' | grep -iE 'msvcp|vcruntime|api-ms-win-crt|libstdc|libgcc' || true)
        fi ;;
esac
[ -z "$others" ] || { printf 'it needs more than the system has:\n%s\n' "$others"; exit 1; }

mkdir "$folder/Книги"
cat > "$folder/Книги/ёж.fb2" <<'BOOK'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>sf</genre>
<author><first-name>Анна</first-name><last-name>Ким</last-name></author><book-title>Ёлка</book-title>
<lang>ru</lang></title-info></description><body><section><p>Текст.</p></section></body></FictionBook>
BOOK
expect 'dorli-cpp ' "$dorli" --version
expect 'New: 1' "$dorli" --scan "$folder/Книги"
expect 'Анна Ким - Ёлка' "$dorli" --find 'title:елка'
expect 'Books: 1' "$dorli" --backup "$folder/cards.zip"
expect 'the same: 1' "$dorli" --import "$folder/cards.zip"

# The windows, where there is a program that gives a terminal: Alt+X closes them.
if [ "$(uname -s)" = Linux ] && command -v script > /dev/null; then
    printf 'stty rows 24 cols 80\nexec "%s"\n' "$dorli" > "$folder/start"
    windows() { (sleep 2; printf '\033x'; sleep 2) | TERM=xterm timeout 20 script -qec "sh $folder/start" /dev/null; }
    expect 'Ёлка' windows
fi
echo 'It works here.'
