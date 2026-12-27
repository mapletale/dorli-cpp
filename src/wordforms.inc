// Made from dorlib/wordforms.py of Dornix Library: words that follow no rule, and endings with what may stand in their
// place. '' is nothing.

constexpr const char* english_irregular =
R"(be: am is are was were been being
have: has had having
do: does did done
go: goes went gone
say: said
make: made
get: got gotten
see: saw seen
come: came
take: took taken
know: knew known
think: thought
give: gave given
find: found
tell: told
feel: felt
become: became
leave: left
bring: brought
begin: began begun
keep: kept
hold: held
write: wrote written
stand: stood
hear: heard
mean: meant
meet: met
run: ran
pay: paid
sit: sat
speak: spoke spoken
lie: lay lain lying
lay: laid
lead: led
grow: grew grown
lose: lost
fall: fell fallen
send: sent
build: built
understand: understood
draw: drew drawn
break: broke broken
spend: spent
rise: rose risen
arise: arose arisen
drive: drove driven
buy: bought
wear: wore worn
choose: chose chosen
eat: ate eaten
drink: drank drunk
sing: sang sung
swim: swam swum
ring: rang rung
sink: sank sunk
shrink: shrank shrunk
spring: sprang sprung
fly: flew flown
throw: threw thrown
blow: blew blown
show: shown
win: won
catch: caught
teach: taught
seek: sought
fight: fought
sell: sold
sleep: slept
sweep: swept
weep: wept
creep: crept
deal: dealt
dream: dreamt
learn: learnt
burn: burnt
spell: spelt
smell: smelt
spill: spilt
spoil: spoilt
lean: leant
leap: leapt
kneel: knelt
light: lit
shoot: shot
shine: shone
strike: struck stricken
stick: stuck
sting: stung
swing: swung
cling: clung
fling: flung
wring: wrung
hang: hung
dig: dug
spin: spun
bind: bound
grind: ground
wind: wound
steal: stole stolen
freeze: froze frozen
swear: swore sworn
tear: tore torn
bear: bore born borne
forget: forgot forgotten
forgive: forgave forgiven
forbid: forbade forbidden
hide: hid hidden
bite: bit bitten
ride: rode ridden
shake: shook shaken
wake: woke woken
awake: awoke awoken
weave: wove woven
bend: bent
lend: lent
breed: bred
feed: fed
bleed: bled
flee: fled
speed: sped
slide: slid
tread: trod trodden
stride: strode
strive: strove striven
bid: bade
beat: beaten
withdraw: withdrew withdrawn
overcome: overcame
mistake: mistook mistaken
undergo: underwent undergone
slay: slew slain
smite: smote smitten
forsake: forsook forsaken
cleave: clove cloven
bereave: bereft
can: could
will: would
shall: should
may: might
man: men
woman: women
child: children
foot: feet
tooth: teeth
goose: geese
mouse: mice
louse: lice
ox: oxen
person: people
brother: brethren
die: dying dice
tie: tying
good: better best
well: better best
bad: worse worst
ill: worse worst
little: less least
much: more most
many: more most
far: farther farthest further furthest
old: elder eldest
I: me my mine myself
he: him his himself
she: her hers herself
it: its itself
we: us our ours ourselves
they: them their theirs themselves
you: your yours yourself yourselves
who: whom whose
this: these
that: those
not: n't
)";

constexpr const char* english_endings =
R"('s > ''
s' > s ''
ies > y ie
ves > f fe ve
es > '' e is
s > ''
ied > y
ed > '' e
d > e
ying > ie y
ing > '' e
in' > '' e ing
iest > y
est > '' e
ier > y
er > '' e
ily > y
ly > '' le
eth > '' e
ness > ''
)";

constexpr const char* french_irregular =
R"(être: suis es est sommes êtes sont étais était étions étiez étaient fus fut fûmes furent serai sera serez serons seront serait seraient sois soit soyez soient été étant fût
avoir: ai as a avons avez ont avais avait avions aviez avaient eus eut eûmes eurent aurai aura aurez aurons auront aurait auraient aie ait ayez aient eu ayant eût
aller: vais vas va vont irai ira iras irons irez iront irait iraient aille aillent
faire: fais fait faites font faisais faisait faisaient fis fit firent ferai fera ferez feront ferait feraient fasse fassent faisant fît
dire: dis dit dites disent disais disait disaient dirent dirai dira diront dise disant
pouvoir: peux peut pouvons pouvez peuvent pouvais pouvait pouvaient pus put purent pourrai pourra pourront pourrait pourraient puisse puissent pu puis pût
vouloir: veux veut voulons voulez veulent voulait voulaient voulut voulurent voudra voudrait voudrais voudraient veuille veuillez voulu
devoir: dois doit devons devez doivent devait devaient dut durent devra devrait devraient dû due
savoir: sais sait savons savez savent savait savaient sut surent saura saurait sache su sachant
voir: vois voit voyons voyez voient voyait voyaient vis vit virent verra verrait verront voie vu vue vus vues voyant
venir: viens vient venons venez viennent venait venaient vint vinrent viendra viendrait vienne venu venue venus
revenir: reviens revient reviennent revenait revint revinrent reviendra revenu revenue
devenir: devient deviennent devenait devint devinrent deviendra devenu devenue
tenir: tiens tient tenons tiennent tenait tenaient tint tinrent tiendra tenu tenue tenant
prendre: prends prend prenons prenez prennent prenait prenaient prit prirent prendra prenne pris prise prenant
comprendre: comprends comprend comprennent comprenait comprit compris comprise
apprendre: apprend apprennent apprit appris
mettre: mets met mettons mettez mettent mettait mettaient mit mirent mettra mette mis mise mettant
croire: crois croit croyons croyez croient croyait croyaient crut crurent croira cru croyant
boire: bois boit buvons boivent buvait but burent bu buvant
lire: lis lit lisons lisent lisait lut lurent lu lue lisant
écrire: écris écrit écrivons écrivent écrivait écrivit écrivirent écrite écrivant
vivre: vis vit vivons vivent vivait vécut vécurent vécu vivant
suivre: suis suit suivent suivait suivit suivirent suivi suivant
connaître: connais connaît connaissons connaissent connaissait connut connu connue
paraître: paraît paraissent paraissait parut parurent paru
naître: naît naissent naquit naquirent né née nés
mourir: meurs meurt meurent mourait mourut moururent mourra mort morte morts
courir: cours court courent courait courut coururent courra couru courant
recevoir: reçois reçoit reçoivent recevait reçut reçurent reçu reçue
apercevoir: aperçoit aperçut aperçu
asseoir: assied assit assis assise
ouvrir: ouvre ouvrent ouvrait ouvrit ouvrirent ouvert ouverte
offrir: offre offrait offrit offert offerte
craindre: crains craint craignait craignit
rire: ris rit rient riait rirent ri riant
falloir: faut fallait fallut faudra faudrait fallu
valoir: vaut valent valait valut vaudra valu
pleuvoir: pleut pleuvait plut
conduire: conduit conduisait conduisit conduisirent
oeil: yeux
ciel: cieux
monsieur: messieurs
madame: mesdames
beau: bel belle belles beaux
nouveau: nouvel nouvelle nouvelles
vieux: vieil vieille vieilles
fou: fol folle
blanc: blanche blanches
long: longue longues
doux: douce douces
bon: meilleur meilleure
)";

constexpr const char* french_endings =
R"(aux > al ail au
eaux > eau
s > ''
x > ''
euses > eux eur
euse > eux eur
trices > teur
trice > teur
ves > f
ve > f
ères > er
ère > er
ées > er é
ée > er é
és > er é
é > er
elles > el
elle > el
ennes > en
enne > en
onnes > on
onne > on
ettes > et
ette > et
es > '' er e
e > '' er
issaient > ir
issait > ir
issais > ir
issant > ir
issent > ir
issons > ir
issez > ir
irent > ir re
it > ir re
is > ir re
ies > ir
ie > ir
i > ir
us > re ir
ue > re ir
u > re ir
eraient > er
erait > er
erais > er
eront > er
erons > er
erez > er
erai > er
eras > er
era > er
raient > r re
rait > r re
ront > r re
ra > r re
rai > r re
èrent > er
aient > er ir re
ait > er ir re
ais > er ir re
ions > er ir re
iez > er ir re
ons > er ir re
ez > er ir re
ent > er ir re
ant > er ir re
a > er
ai > er
as > er
t > re ''
ment > '' e
)";

constexpr const char* russian_irregular =
R"(быть: был была было были есть буду будешь будет будем будете будут будь будьте суть будучи бывший
идти: иду идешь идет идем идете идут шел шла шло шли иди идите шедший идущий
прийти: приду придет придут пришел пришла пришло пришли придя
уйти: уйду уйдет уйдут ушел ушла ушло ушли уйдя
выйти: выйду выйдет выйдут вышел вышла вышло вышли выйдя
войти: войду войдет войдут вошел вошла вошло вошли войдя
найти: найду найдет найдут нашел нашла нашло нашли найдя найденный
пойти: пойду пойдет пойдут пошел пошла пошло пошли пойдем
подойти: подойду подойдет подошел подошла подошло подошли подойдя
пройти: пройду пройдет прошел прошла прошло прошли пройдя
дойти: дойду дойдет дошел дошла дошло дошли
зайти: зайду зайдет зашел зашла зашло зашли
перейти: перейду перейдет перешел перешла перешло перешли перейдя
сойти: сойду сойдет сошел сошла сошло сошли сойдя
отойти: отойду отойдет отошел отошла отошло отошли отойдя
обойти: обойду обойдет обошел обошла обошло обошли обойдя
произойти: произойдет произошел произошла произошло произошли
ехать: еду едешь едет едем едете едут
поехать: поеду поедет поедут поедем
приехать: приеду приедет приедут
есть: ем ешь ест едим едите едят ел ела ело ели
дать: дам дашь даст дадим дадите дадут
хотеть: хочу хочешь хочет хотим хотите хотят
мочь: могу можешь может можем можете могут мог могла могло могли
смочь: смогу сможешь сможет сможем смогут смог смогла смогло смогли
помочь: помогу поможет помогут помог помогла помогли
взять: возьму возьмешь возьмет возьмем возьмете возьмут возьми возьмите
понять: пойму поймешь поймет поймем поймут пойми
принять: приму примет примут прими
поднять: подниму поднимет поднимут подними
снять: сниму снимет снимут сними
занять: займу займет займут
начать: начну начнет начнут начни
стать: стану станет станут станем стань
встать: встану встанет встанут встань
умереть: умру умрет умрут умер умерла умерло умерли
жить: живу живешь живет живем живете живут
плыть: плыву плывет плывут
лечь: лягу ляжет лягут лег легла легли ляг
сесть: сяду сядет сядут сел села село сели сядь
звать: зову зовешь зовет зовем зовут
позвать: позову позовет позовут
брать: беру берешь берет берем берете берут
собрать: соберу соберет соберут
убрать: уберу уберет уберут
ждать: жду ждешь ждет ждем ждут
гнать: гоню гонит гонят
спать: сплю спишь спит спим спят
пить: пью пьешь пьет пьем пьют пей
бить: бью бьешь бьет бьют бей
лить: лью льет льют лей
вить: вью вьет вьют
петь: пою поешь поет поем поют пой
слать: шлю шлет шлют
послать: пошлю пошлет пошлют
сжечь: сожгу сожжет сожгут сжег сожгла сожгли
жечь: жгу жжет жгут жег жгла жгли
лгать: лгу лжет лгут
бежать: бегу бежишь бежит бегут беги
человек: люди людей людям людьми людях
ребенок: дети детей детям детьми детях
мать: матери матерью матерей матерям матерями матерях
дочь: дочери дочерью дочерей дочерям дочерьми дочерях
брат: братья братьев братьям братьями братьях
друг: друзья друзей друзьям друзьями друзьях
сын: сыновья сыновей сыновьям сыновьями сыновьях
муж: мужья мужей мужьям
стул: стулья стульев стульям
дерево: деревья деревьев деревьям деревьями деревьях
лист: листья листьев листьям листьями листьях
крыло: крылья крыльев крыльям крыльями крыльях
перо: перья перьев перьям перьями
небо: небеса небес небесам небесами небесах
чудо: чудеса чудес чудесам чудесами чудесах
ухо: уши ушей ушам ушами ушах
око: очи очей очам очами очах
плечо: плечи плеч плечам плечами плечах
колено: колени коленей коленям коленями коленях
время: времени временем времена времен временам временами временах
имя: имени именем имена имен именам именами именах
пламя: пламени пламенем
знамя: знамени знаменем знамена знамен
путь: пути путем путей путям путями путях
день: дня дню днем дне дни дней дням днями днях
год: лет годы
яйцо: яиц
хороший: лучше лучший
плохой: хуже худший
большой: больше больший
маленький: меньше меньший
много: больше
мало: меньше
хорошо: лучше
плохо: хуже
я: меня мне мной мною
ты: тебя тебе тобой тобою
он: его ему им нем него нему ним
она: ее ей ею ней нее нею
они: их им ими них ним ними
мы: нас нам нами
вы: вас вам вами
себя: себе собой собою
что: чего чему чем
кто: кого кому кем ком
весь: вся все всего всей всему всю всем всех всеми
этот: эта это эти этого этой этому эту этим этих этими этом
тот: та то те того той тому ту тем тех теми том
сам: сама само сами самого самой самому самих самим самими
мой: моя мое мои моего моей моему мою моим моих моими моем
твой: твоя твое твои твоего твоей твоему твою твоим твоих твоими
свой: своя свое свои своего своей своему свою своим своих своими своем
наш: наша наше наши нашего нашей нашему нашу нашим наших нашими
ваш: ваша ваше ваши вашего вашей вашему вашу вашим ваших вашими
чей: чья чье чьи чьего чьей
один: одна одно одни одного одной одному одну одним одних
два: две двух двум двумя
три: трех трем тремя
вести: веду ведет ведут вел вела вело вели
привести: приведу приведет приведут привел привела привело привели
провести: проведу проведет проведут провел провела провело провели
перевести: переведу переведет переведут перевел перевела перевело перевели
довести: доведет доведут довел довела довело довели
завести: заведу заведет завел завела завело завели
вывести: выведет вывел вывела вывело вывели
отвести: отведет отвел отвела отвело отвели
цвести: цветет цветут цвел цвела цвело цвели
расти: расту растет растут рос росла росло росли
вырасти: вырастет вырастут вырос выросла выросло выросли
)";

constexpr const char* russian_nouns =
R"(иями > ий ие ия
ьями > ья ье ей
ами > '' а о
ями > ь я й е
ием > ий ие ия
ием > ий ие ия
иям > ий ие ия
иях > ий ие ия
ией > ия ий ие
ьев > ья ье ей
ьям > ья ье ей
ьях > ья ье ей
ьей > ья ье ей
ьем > ья ье ей
ом > '' а о
ов > '' а о
ам > '' а о
ах > '' а о
ою > '' а о
ой > а
ем > '' ь й е
ев > й '' ь
ей > ь я й '' е ья
ям > ь я й е
ях > ь я й е
ею > я а
ью > ь
ии > ия ий ие
ию > ий ие ия
ий > ия ие
ия > ия ий ие
ье > ья ье ей
ьи > ья ье ей
ья > ья ье ей
ью > ья ье ей
а > '' а о
у > '' а о
ы > '' а о
е > '' а о ь я й
и > '' а ь я й
я > ь й е я
ю > ь й е я
)";

constexpr const char* russian_adjectives =
R"(ейшего > ый ий
ейший > ый ий
ейшая > ый ий
ейшее > ый ий
ейшие > ый ий
айший > ый ий
айшая > ый ий
ого > ый ий ой
его > ый ий ой
ому > ый ий ой
ему > ый ий ой
ыми > ый ий ой
ими > ый ий ой
ым > ый ий ой
им > ый ий ой
ом > ый ий ой
ем > ый ий ой
ая > ый ий ой
яя > ый ий ой
ую > ый ий ой
юю > ый ий ой
ой > ый ий ой
ей > ый ий ой
ою > ый ий ой
ею > ый ий ой
ое > ый ий ой
ее > ый ий ой
ые > ый ий ой
ие > ый ий ой
ых > ый ий ой
их > ый ий ой
)";

constexpr const char* russian_short =
R"(ее > ый ой
ей > ый ой
а > ый ий ой
о > ый ий ой
ы > ый ий ой
)";

constexpr const char* russian_verbs =
R"(енного > ить еть ти
енному > ить еть ти
енными > ить еть ти
вшего > ть
вшему > ть
вшими > ть
нного > ть
нному > ть
нными > ть
енный > ить еть ти
енная > ить еть ти
енное > ить еть ти
енные > ить еть ти
енной > ить еть ти
енным > ить еть ти
енных > ить еть ти
енную > ить еть ти
енном > ить еть ти
ющего > ть ять
ющему > ть ять
ющими > ть ять
ущего > ать ти
ущему > ать ти
ущими > ать ти
ащего > ить еть ать ять
ящего > ить еть ать ять
ящему > ить еть ать ять
ящими > ить еть ать ять
емого > ть ить ять
имого > ть ить ять
вший > ть
вшая > ть
вшее > ть
вшие > ть
вшей > ть
вшим > ть
вших > ть
вшую > ть
вшем > ть
нный > ть
нная > ть
нное > ть
нные > ть
нной > ть
нным > ть
нных > ть
нную > ть
нном > ть
того > ть
тому > ть
тыми > ть
ющий > ть ять
ющая > ть ять
ющее > ть ять
ющие > ть ять
ющей > ть ять
ющим > ть ять
ющих > ть ять
ющую > ть ять
ющем > ть ять
ущий > ать ти
ущая > ать ти
ущее > ать ти
ущие > ать ти
ущей > ать ти
ущим > ать ти
ущих > ать ти
ущую > ать ти
ущем > ать ти
ащий > ить еть ать ять
ащая > ить еть ать ять
ащее > ить еть ать ять
ащие > ить еть ать ять
ащей > ить еть ать ять
ащих > ить еть ать ять
ащим > ить еть ать ять
ящий > ить еть ать ять
ящая > ить еть ать ять
ящее > ить еть ать ять
ящие > ить еть ать ять
ящей > ить еть ать ять
ящим > ить еть ать ять
ящих > ить еть ать ять
ящую > ить еть ать ять
емый > ть ить ять
емая > ть ить ять
емое > ть ить ять
емые > ть ить ять
емой > ть ить ять
емых > ть ить ять
имый > ть ить ять
имая > ть ить ять
имое > ть ить ять
имые > ть ить ять
имых > ть ить ять
вши > ть
ена > ить еть ти
ено > ить еть ти
ены > ить еть ти
тый > ть
тая > ть
тое > ть
тые > ть
той > ть
тым > ть
тых > ть
тую > ть
том > ть
ешь > ать ять ть ти еть
ете > ать ять ть ти еть
ишь > ить еть ать ять
ите > ить еть ать ять
нет > нуть
нут > нуть
нем > нуть
йте > ть ять
ите > ить ать еть ти
ла > ть
ло > ть
ли > ть
на > ть
но > ть
ны > ть
ен > ить еть ти
та > ть
то > ть
ты > ть
ет > ать ять ть ти еть
ем > ать ять ть ти еть
ут > ать ять ть ти еть
ют > ать ять ть ти еть
ит > ить еть ать ять
им > ить еть ать ять
ат > ить еть ать ять
ят > ить еть ать ять
ну > нуть
ла > ти
ло > ти
ли > ти
л > ть
в > ть
н > ть
т > ть
у > ать ить еть ять ть ти нуть
ю > ать ить еть ять ть ти нуть
й > ть ять
и > ить ать еть ти
я > ть ать ить еть ять ти
а > ть ать ить еть ять ти
)";
