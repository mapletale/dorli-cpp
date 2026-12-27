#include "help.h"

#include "translation.h"

namespace dorli {

namespace {

constexpr const char* english = R"(## The list of books
Enter            read the book from the place where you stopped
F4               the card of the book
F9               continue reading: the last books you opened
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

## Facts about books
The facts come from the book file and from metadata.opf (calibre).
Ctrl+D           find facts online for the book or the marked books;
                 you choose what to save. Only the title, the author and
                 the ISBN are sent, and only by this command.
Library, Sources of facts   switch the sources on and off

## The opinion of an AI
Ctrl+P           copy a request about the book (or up to 10 marked
                 books) to the clipboard; paste it into any AI chat
Ctrl+V           take the answer you have copied from the chat: score,
                 how well known the book is, age, what to read next,
                 tags. You choose what goes into the card.
The program itself sends nothing. The request holds the facts of the
book, never its text, your tags, notes or ratings.
ai:>=8   fame:>=4   age:<=12     find books by the opinion of the AI

## Adding books
F2               scan the folders: only new and changed files
F3               add one book: FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
PDF, MOBI, AZW3, RTF, DOC, DJVU, CBZ, CBR and CHM get a card too, and
Enter opens them in another program.
A .dlbook file brings its card and notes along.
Library, Folders which folders are scanned, with or without text files
A book is recognized by its contents. If its file is moved or renamed,
the card and the place stay with it after the next scan.
The files of books are never changed, and deleted only if you say so.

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

## Book folder
New books are copied into one folder of the library, if you agree.
Then you can have the originals deleted; every copy is checked first.
Originals stay in calibre libraries, in Dornix Library and in archives
with other files.
Library, Book folder     copy the books added before, choose another
                 folder, switch copying and the question on and off
Book, Delete the file    the files of one book, the copy too, for good

## Backup, and cards from another library
Library, Back up the library   one ZIP file with all the cards: notes,
                 tags, places in books; with the books or without them
Library, Bring cards in      from a backup, or from Dornix Library
Add - what you have here stays, the other cards fill the gaps, notes
and tags of both sides are kept. It can be repeated at any time.
Replace - the library becomes the same as the backup.
Books of the backup that are not on this computer go to the book folder.
Before both, the present library is saved to its folder "backups".

## Program
F10, Alt+letter  menu
View, Language   interface language
Alt+X, Ctrl+Q    exit)";

constexpr const char* russian = R"(## Список книг
Enter            читать книгу с места, где вы остановились
F4               карточка книги
F9               продолжить чтение: последние открытые книги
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

## Сведения о книгах
Сведения берутся из файла книги и из metadata.opf (calibre).
Ctrl+D           найти сведения в сети для книги или отмеченных книг;
                 вы выбираете, что сохранить. Отправляются только
                 название, автор и ISBN и только этой командой.
Библиотека, Источники сведений   включить и выключить

## Мнение ИИ
Ctrl+P           скопировать запрос о книге (или об отмеченных, до 10)
                 в буфер обмена; вставьте его в любой чат с ИИ
Ctrl+V           взять ответ, скопированный из чата: оценка,
                 известность, возраст, что читать дальше, теги.
                 Вы выбираете, что попадёт в карточку.
Сама программа ничего не отправляет. В запросе есть сведения о книге,
но нет её текста, ваших тегов, заметок и оценок.
ai:>=8   fame:>=4   age:<=12     найти книги по мнению ИИ

## Добавление книг
F2               сканировать папки: только новые и изменённые файлы
F3               добавить: FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
У PDF, MOBI, AZW3, RTF, DOC, DJVU, CBZ, CBR и CHM тоже есть карточка,
а Enter открывает их в другой программе.
Файл .dlbook приносит с собой карточку и заметки.
Библиотека, Папки   какие папки сканировать и брать ли текстовые файлы
Книга узнаётся по содержимому. Если файл переместили или переименовали,
карточка и место чтения останутся при нём после следующего сканирования.
Файлы книг никогда не меняются, а удаляются, только если вы велите.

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

## Папка книг
Новые книги копируются в одну папку библиотеки, если вы согласны.
Потом можно удалить оригиналы; каждая копия сначала проверяется.
Остаются оригиналы в библиотеке calibre, в Dornix Library и в архивах
с другими файлами.
Библиотека, Папка книг   скопировать добавленные раньше, выбрать другую
                 папку, включить и выключить копирование и вопрос
Книга, Удалить файл      файлы одной книги, и копию тоже, насовсем

## Резервная копия и карточки из другой библиотеки
Библиотека, Резервная копия библиотеки   один файл ZIP: все карточки
                 с заметками, тегами и местом; с книгами или без них
Библиотека, Перенести карточки сюда   из копии или из Dornix Library
Добавить - всё, что есть здесь, останется, другие карточки заполнят
пробелы, заметки и теги сохранятся с обеих сторон. Можно повторять.
Заменить - библиотека станет такой, как в копии.
Книги из копии, которых нет на этом компьютере, попадут в папку книг.
Перед этим нынешняя библиотека сохраняется в свою папку «backups».

## Программа
F10, Alt+буква   меню
Вид, Язык        язык интерфейса
Alt+X, Ctrl+Q    выход)";

constexpr const char* french = R"(## La liste des livres
Entrée           lire le livre là où vous vous êtes arrêté
F4               la fiche du livre
F9               reprendre la lecture : les derniers livres ouverts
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

## Informations sur les livres
Elles viennent du fichier et de metadata.opf (calibre).
Ctrl+D           chercher en ligne pour le livre ou les livres marqués ;
                 vous choisissez quoi garder. Seuls le titre, l'auteur
                 et l'ISBN sont envoyés, par cette commande seulement.
Bibliothèque, Sources d'informations   les activer, les désactiver

## L'avis d'une IA
Ctrl+P           copier une demande sur le livre (ou sur 10 livres
                 marqués au plus) ; collez-la dans un chat d'IA
Ctrl+V           prendre la réponse copiée du chat : note, notoriété,
                 âge, que lire ensuite, étiquettes. Vous choisissez
                 ce qui va dans la fiche.
Le programme n'envoie rien. La demande contient les informations du
livre, jamais son texte, ni vos étiquettes, notes ou remarques.
ai:>=8   fame:>=4   age:<=12     chercher selon l'avis de l'IA

## Ajouter des livres
F2               analyser les dossiers : fichiers nouveaux et modifiés
F3               ajouter : FB2, EPUB, DOCX, ODT, HTML, MD, TXT, ZIP
PDF, MOBI, AZW3, RTF, DOC, DJVU, CBZ, CBR et CHM ont aussi une fiche ;
Entrée les ouvre dans un autre programme.
Un fichier .dlbook apporte sa fiche et ses notes.
Bibliothèque, Dossiers   quels dossiers, avec ou sans fichiers texte
Un livre est reconnu à son contenu. Si son fichier est déplacé ou
renommé, la fiche et la page restent avec lui après l'analyse suivante.
Les fichiers des livres ne sont jamais modifiés, et supprimés seulement
si vous le demandez.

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

## Dossier des livres
Les nouveaux livres sont copiés dans un seul dossier, si vous voulez.
Les originaux peuvent ensuite être supprimés ; la copie est vérifiée.
Ils restent dans calibre, dans Dornix Library et dans les archives avec
d'autres fichiers.
Bibliothèque, Dossier des livres   copier les livres déjà ajoutés,
                 changer de dossier, activer la copie et la question
Livre, Supprimer le fichier   les fichiers d'un livre et sa copie

## Sauvegarde et fiches d'une autre bibliothèque
Bibliothèque, Sauvegarder la bibliothèque   un seul fichier ZIP : les
                 fiches, notes, positions ; avec ou sans les livres
Bibliothèque, Importer des fiches   d'une copie ou de Dornix Library
Ajouter : ce que vous avez ici reste, les autres fiches comblent les
vides, les notes des deux côtés sont gardées. On peut recommencer.
Remplacer : la bibliothèque devient celle de la sauvegarde.
Les livres absents de cet ordinateur vont dans le dossier des livres.
Avant cela, la bibliothèque actuelle va dans son dossier « backups ».

## Programme
F10, Alt+lettre  menu
Affichage, Langue   langue de l'interface
Alt+X, Ctrl+Q    quitter)";

// The parts about reading and notes.
constexpr const char* english_reading = R"(## Reading
Right, PgDn, Space       next page
Left, PgUp, Backspace    previous page
Home, End                start and end of the book
Tab                      contents
G                        go to a page or a percent (50%)
/, N                     find, find next
F                        footnotes and links of the page
U, Alt+Left              back to the place before a jump
B                        put or remove a bookmark
L                        all bookmarks, highlights and comments
J                        justify the lines
+, -                     page width
1, 2, 0                  one page, two pages, automatic
Esc, Q                   back to the list; the place is remembered

## Highlights and comments in a book
Enter                    show the cursor; Esc hides it
arrows, PgUp, PgDn       move it by words, lines and pages
Shift+arrows, mouse      select the text; or Space, then arrows
1 2 3 4 5 6              highlight: yellow, green, blue, pink, orange,
                         purple; the same keys change the color
H                        highlight with the last color
C                        comment: on the selected text, on the highlight
                         or, if there is none, on the paragraph
Del                      remove the highlight under the cursor
Enter                    open the footnote, or the menu of all this
Y, Ctrl+C                copy with the author and title, copy the text
In the margin: > bookmark, * comment. Click a highlight to see its
comment at the bottom of the screen.

## Translating words
T                        translate the word at the cursor or the chosen
                         text; without the cursor - type any word
T in the window          look up another word
Library, Dictionaries    download free dictionaries of FreeDict, add
                 your own: StarDict, DSL, dictd. They work offline.
A form is found by its base word: went - go, mice - mouse.

## Lists of notes
Ctrl+N                   notes of the selected book
List, Notes of all the books      the same for the whole library
Enter                    open the book at this place
letters, Tab             filter by a word, by kind and color
F4, F6, Del              edit the comment, the color; delete
F3                       comment on the whole book
F2                       save what is listed as Markdown
notes:any  comment:word  books with notes, with a word in the notes
Book, Pack with the notes   one .dlbook file: the book, its card and
                 notes. On another computer add it like any book.

)";

constexpr const char* russian_reading = R"(## Чтение
Вправо, PgDn, пробел     следующая страница
Влево, PgUp, Backspace   предыдущая страница
Home, End                начало и конец книги
Tab                      оглавление
G                        перейти к странице или проценту (50%)
/, N                     поиск, искать дальше
F                        сноски и ссылки на странице
U, Alt+Влево             вернуться туда, откуда был переход
B                        поставить или убрать закладку
L                        все закладки, выделения и комментарии
J                        выравнивание по ширине
+, -                     ширина страницы
1, 2, 0                  одна страница, разворот, автоматически
Esc, Q                   назад к списку; место запоминается

## Выделения и комментарии в книге
Enter                    показать курсор; Esc убирает его
стрелки, PgUp, PgDn      двигать по словам, строкам и страницам
Shift+стрелки, мышь      выделить текст; или пробел, потом стрелки
1 2 3 4 5 6              цвет: жёлтый, зелёный, голубой, розовый,
                         оранжевый, фиолетовый; ими же меняют цвет
H                        выделить последним цветом
C                        комментарий: к выделенному тексту или,
                         если ничего не выделено, к абзацу
Del                      убрать выделение под курсором
Enter                    открыть сноску или меню со всем этим
Y, Ctrl+C                копировать с автором и названием, без них
На полях: > закладка, * комментарий. Щёлкните по выделению, и
комментарий появится внизу экрана.

## Перевод слов
T                        перевести слово под курсором или выделенный
                         текст; без курсора - набрать любое слово
T в окне перевода        найти другое слово
Библиотека, Словари      скачать бесплатные словари FreeDict,
                 добавить свои: StarDict, DSL, dictd. Работают без сети.
Форма слова находится по начальной: went - go, людей - человек.

## Списки заметок
Ctrl+N                   заметки выбранной книги
Список, Заметки всех книг         то же для всей библиотеки
Enter                    открыть книгу на этом месте
буквы, Tab               отбор по слову, по виду и цвету
F4, F6, Del              изменить комментарий, цвет; удалить
F3                       комментарий ко всей книге
F2                       сохранить список в Markdown
notes:any  comment:слово книги с заметками, со словом в заметках
Книга, Упаковать с заметками   один файл .dlbook: книга, карточка и
                 заметки. На другом компьютере добавьте его как книгу.

)";

constexpr const char* french_reading = R"(## Lecture
Droite, PgSuiv, Espace   page suivante
Gauche, PgPréc, Retour   page précédente
Début, Fin               début et fin du livre
Tab                      sommaire
G                        aller à une page ou à un pourcentage (50%)
/, N                     chercher, chercher la suite
F                        notes et liens de la page
U, Alt+Gauche            revenir à l'endroit d'avant le saut
B                        mettre ou enlever un signet
L                        signets, surlignages et commentaires
J                        justifier les lignes
+, -                     largeur de page
1, 2, 0                  une page, deux pages, automatique
Échap, Q                 retour à la liste ; la position est retenue

## Surlignages et commentaires dans un livre
Entrée                   montrer le curseur ; Échap le cache
flèches, PgPréc, PgSuiv  avancer par mots, lignes et pages
Maj+flèches, souris      sélectionner ; ou Espace, puis les flèches
1 2 3 4 5 6              jaune, vert, bleu, rose, orange, violet ;
                         les mêmes touches changent la couleur
H                        surligner avec la dernière couleur
C                        commenter la sélection, le surlignage ou,
                         à défaut, le paragraphe
Suppr                    enlever le surlignage sous le curseur
Entrée                   ouvrir la note, ou le menu de tout cela
Y, Ctrl+C                copier avec l'auteur et le titre, ou sans
En marge : > signet, * commentaire. Cliquez sur un surlignage pour
voir son commentaire en bas de l'écran.

## Traduire des mots
T                        traduire le mot sous le curseur ou la
                         sélection ; sans curseur, taper un mot
T dans la fenêtre        chercher un autre mot
Bibliothèque, Dictionnaires   télécharger ceux de FreeDict, ajouter
                 les vôtres : StarDict, DSL, dictd. Sans internet.
Une forme mène au mot de base : went - go, chevaux - cheval.

## Listes de notes
Ctrl+N                   notes du livre choisi
Liste, Notes de tous les livres   pour toute la bibliothèque
Entrée                   ouvrir le livre à cet endroit
lettres, Tab             filtrer par mot, par genre et couleur
F4, F6, Suppr            modifier le commentaire, la couleur ; effacer
F3                       commentaire sur tout le livre
F2                       enregistrer la liste en Markdown
notes:any  comment:mot   livres avec notes, avec un mot dans les notes
Livre, Réunir avec les notes   un fichier .dlbook : le livre, sa fiche
                 et ses notes. Ajoutez-le ailleurs comme un livre.

)";

std::string text_in_language(const char* in_english, const char* in_russian, const char* in_french) {
    const std::string language = interface_language();
    return language == "ru" ? in_russian : language == "fr" ? in_french : in_english;
}

}  // namespace

std::string help_text() {
    std::string text = text_in_language(english, russian, french);
    const std::string heading = text_in_language("## Typing texts", "## Ввод текста", "## Écrire un texte");
    return text.insert(text.find(heading), help_about_reading());
}

std::string help_about_reading() { return text_in_language(english_reading, russian_reading, french_reading); }

}  // namespace dorli
