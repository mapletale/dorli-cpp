#include "help.h"

#include "translation.h"

namespace dorli {

namespace {

constexpr const char* english = R"(## The list of books
Enter, F4        the card of the book
letters          filter by author, title, series, tags or file name
Backspace, Esc   shorten the filter, clear it
Ins, Space       mark a book (Space - while the filter is empty)
Ctrl+A           mark all the books on the list; Esc removes the marks
F5, Shift+F5     sort by any column, reverse the order
                 (or click a column title)

## Searching
tolstoy war      books with both words
"war and peace"  the exact phrase
tag:sf           a tag or a genre; tag:"=War prose" - exactly this one
author: title: series: genre: lang: publisher: isbn: format: note:
rating:>=4   year:1860..1870   read:>50   status:reading
tag:none   series:any            the field is empty, is filled in
-tag:sf          everything except;  tag:sf OR tag:fantasy;  ( )

## Tags and virtual libraries
Tab              go to the panel with tags, authors, series, then to
                 the panel of the book, and back
                 Enter - show only these books, Space - add a condition
Click a tag, an author, a genre, a year, a score or any other colored
value - in the panels and in the card - to see only such books.
Click it once more in the panel, or press Esc, to see all of them.
In the panel of the book: Up, Down, the wheel scroll the text, Left and
Right choose a value or the button that opens the card.
Ctrl+T           tags of the book, or of all the marked books
Ctrl+L           virtual libraries: searches saved as libraries
Ctrl+B, Ctrl+E   show or hide the panel with tags, the panel of the book
Library, Tags of the library   rename, join and delete tags

## Adding books
F2               scan the folders: only new and changed files
F3               add one book: FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
Library, Folders which folders are scanned, with or without text files
A book is recognized by its contents. If its file is moved or renamed,
the card and the place stay with it after the next scan.
The files of books are never changed or deleted.

## The card
F4               the card of the book, or of all the marked books
arrows, Tab      choose a field; PgUp, PgDn, the wheel scroll the card
Enter            edit the field; scanning keeps your version
F                show only the books with the same value of the field
Del              go back to what the book file says
F5               show the cover in another program
F6, F7           status and rating, also for the marked books
F8               remove from the library; the file stays on the disk
Status "Missing" the file is gone: Book, Where is the file

## Typing texts
F2, Ctrl+S       save;  Ctrl+Z, Ctrl+Y   undo, redo
Ctrl+V           paste from the clipboard
A text is kept on the disk while it is typed. If the program or the
computer stops, the text is offered the next time:
Library, Unsaved texts

## Program
F10, Alt+letter  menu
View, Language   interface language
Alt+X, Ctrl+Q    exit)";

constexpr const char* russian = R"(## Список книг
Enter, F4        карточка книги
буквы            фильтр по автору, названию, серии, тегам и имени файла
Backspace, Esc   укоротить фильтр, очистить его
Ins, пробел      отметить книгу (пробел - пока фильтр пуст)
Ctrl+A           отметить все книги в списке; Esc снимает отметки
F5, Shift+F5     сортировка по любому столбцу, обратный порядок
                 (или щёлкните по заголовку столбца)

## Поиск
толстой война    книги, где есть оба слова
"война и мир"    точная фраза
tag:sf           тег или жанр; tag:"=War prose" - только этот
author: title: series: genre: lang: publisher: isbn: format: note:
rating:>=4   year:1860..1870   read:>50   status:reading
tag:none   series:any            поле пустое, поле заполнено
-tag:sf          всё, кроме;  tag:sf OR tag:fantasy;  ( )

## Теги и виртуальные библиотеки
Tab              в панель с тегами, авторами, сериями, затем
                 в панель книги и обратно
                 Enter - только эти книги, пробел - добавить условие
Щёлкните тег, автора, жанр, год, оценку или другое цветное значение
в панелях или в карточке - останутся только такие книги. Ещё один
щелчок в панели или Esc снова покажет все.
В панели книги Вверх, Вниз и колесо прокручивают текст, Влево и Вправо
выбирают значение или кнопку, которая открывает карточку.
Ctrl+T           теги книги или сразу всех отмеченных
Ctrl+L           виртуальные библиотеки: сохранённый запрос
Ctrl+B, Ctrl+E   показать или скрыть панель тегов, панель книги
Библиотека, Теги библиотеки   переименовать, объединить, удалить

## Добавление книг
F2               сканировать папки: только новые и изменённые файлы
F3               добавить: FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
Библиотека, Папки   какие папки сканировать и брать ли текстовые файлы
Книга узнаётся по содержимому. Если файл переместили или переименовали,
карточка и место чтения останутся при нём после следующего сканирования.
Файлы книг никогда не меняются и не удаляются.

## Карточка
F4               карточка книги или сразу всех отмеченных книг
стрелки, Tab     выбрать поле; PgUp, PgDn, колесо - прокрутка карточки
Enter            изменить поле; при сканировании ваш вариант сохранится
F                только книги с тем же значением этого поля
Del              вернуть то, что записано в файле книги
F5               показать обложку в другой программе
F6, F7           статус и оценка, в том числе для отмеченных книг
F8               убрать из библиотеки; файл останется на диске
Статус «Нет файла»   файл пропал: Книга, Где файл

## Ввод текста
F2, Ctrl+S       сохранить;  Ctrl+Z, Ctrl+Y   отменить, вернуть
Ctrl+V           вставить из буфера обмена
Пока вы набираете текст, он хранится на диске. Если программа или
компьютер остановится, в следующий раз текст будет предложен снова:
Библиотека, Несохранённые тексты

## Программа
F10, Alt+буква   меню
Вид, Язык        язык интерфейса
Alt+X, Ctrl+Q    выход)";

constexpr const char* french = R"(## La liste des livres
Entrée, F4       la fiche du livre
lettres          filtrer par auteur, titre, série, étiquettes, fichier
Retour, Échap    raccourcir le filtre, l'effacer
Inser, Espace    marquer un livre (Espace : tant que le filtre est vide)
Ctrl+A           marquer toute la liste ; Échap enlève les marques
F5, Maj+F5       trier par n'importe quelle colonne, inverser l'ordre
                 (ou cliquez sur le titre d'une colonne)

## Rechercher
tolstoï guerre   les livres qui contiennent les deux mots
"guerre et paix" la phrase exacte
tag:sf           étiquette ou genre ; tag:"=War prose" : elle seule
author: title: series: genre: lang: publisher: isbn: format: note:
rating:>=4   year:1860..1870   read:>50   status:reading
tag:none   series:any            le champ est vide, est rempli
-tag:sf          tout sauf ;  tag:sf OR tag:fantasy ;  ( )

## Étiquettes et bibliothèques virtuelles
Tab              aller au panneau des étiquettes, auteurs, séries,
                 puis à celui du livre, et revenir
                 Entrée - ces livres seulement, Espace - une condition
Cliquez une étiquette, un auteur, un genre, une année, une note ou une
autre valeur en couleur, dans les panneaux ou dans la fiche : seuls ces
livres restent. Un second clic dans le panneau ou Échap les rend tous.
Dans le panneau du livre, Haut, Bas et la molette font défiler ; Gauche
et Droite choisissent une valeur ou le bouton qui ouvre la fiche.
Ctrl+T           étiquettes du livre ou de tous les livres marqués
Ctrl+L           bibliothèques virtuelles : recherches enregistrées
Ctrl+B, Ctrl+E   afficher ou cacher le panneau à gauche, celui du livre
Bibliothèque, Étiquettes   renommer, réunir et supprimer

## Ajouter des livres
F2               analyser les dossiers : fichiers nouveaux et modifiés
F3               ajouter : FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
Bibliothèque, Dossiers   quels dossiers, avec ou sans fichiers texte
Un livre est reconnu à son contenu. Si son fichier est déplacé ou
renommé, la fiche et la page restent avec lui après l'analyse suivante.
Les fichiers des livres ne sont jamais modifiés ni supprimés.

## La fiche
F4               la fiche du livre ou de tous les livres marqués
flèches, Tab     choisir un champ ; PgUp, PgDn, molette : défiler
Entrée           modifier le champ ; l'analyse garde votre version
F                seulement les livres avec la même valeur du champ
Suppr            revenir à ce que dit le fichier du livre
F5               montrer la couverture dans un autre programme
F6, F7           état et note, aussi pour les livres marqués
F8               retirer de la bibliothèque ; le fichier reste
État « Absent »  le fichier a disparu : Livre, Où est le fichier

## Écrire un texte
F2, Ctrl+S       enregistrer ;  Ctrl+Z, Ctrl+Y   annuler, rétablir
Ctrl+V           coller le presse-papiers
Le texte est gardé sur le disque pendant que vous l'écrivez. Si le
programme ou l'ordinateur s'arrête, il est proposé la fois suivante :
Bibliothèque, Textes non enregistrés

## Programme
F10, Alt+lettre  menu
Affichage, Langue   langue de l'interface
Alt+X, Ctrl+Q    quitter)";

}  // namespace

std::string help_text() {
    const std::string language = interface_language();
    return language == "ru" ? russian : language == "fr" ? french : english;
}

}  // namespace dorli
