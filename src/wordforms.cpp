#include "wordforms.h"

#include <algorithm>
#include <unordered_map>

#include "regex.h"
#include "search.h"

namespace dorli {

namespace {

#include "wordforms.inc"

using Table = std::unordered_map<Text, std::vector<Text>>;
struct Ending {
    Text end;
    std::vector<Text> bases;
    bool gives(TextView base) const { return std::find(bases.begin(), bases.end(), base) != bases.end(); }
};
using Endings = std::vector<Ending>;
using Words = std::vector<Text>;

// "go: goes went gone" -> went: go
Table table_of(const char* text) {
    Table out;
    for (const Text& line : split_lines(from_utf8(text))) {
        const std::size_t colon = line.find(U':');
        if (colon == line.npos) continue;
        for (const Text& form : split_words(line.substr(colon + 1))) out[form].push_back(line.substr(0, colon));
    }
    return out;
}

Endings endings_of(const char* text) {
    Endings out;
    for (const Text& line : split_lines(from_utf8(text))) {
        Words words = split_words(line);
        if (words.size() < 3) continue;
        Ending e{words[0], {}};
        for (std::size_t i = 2; i < words.size(); ++i) e.bases.push_back(words[i] == U"''" ? Text() : words[i]);
        out.push_back(std::move(e));
    }
    return out;
}

const Words& found(const Table& table, const Text& word) {
    static const Words none;
    const auto i = table.find(word);
    return i == table.end() ? none : i->second;
}

void add(Words& to, const Words& more) { to.insert(to.end(), more.begin(), more.end()); }

bool is_one_of(char32_t c, TextView letters) { return letters.find(c) != letters.npos; }

template <std::size_t N>
bool is_one_of(TextView word, const TextView (&words)[N]) {
    return std::find(std::begin(words), std::end(words), word) != std::end(words);
}

// Is there a stem before this ending?
bool has_ending(TextView word, TextView end) { return word.ends_with(end) && word.size() >= end.size() + 2; }

const Table& english_table() {
    static const Table table = table_of(english_irregular);
    return table;
}
const Table& french_table() {
    static const Table table = table_of(french_irregular);
    return table;
}
const Table& russian_table() {
    static const Table table = table_of(russian_irregular);
    return table;
}

// ---------------------------------------------------------------- English
Words english(const Text& w) {
    static const Endings endings = endings_of(english_endings);
    static const Regex shortened(R"((.+?)(?:n't|'(?:ll|re|ve|d|m))\z)");
    static const std::unordered_map<Text, Text> special = {{U"can't", U"can"}, {U"won't", U"will"}, {U"shan't", U"shall"}, {U"ain't", U"be"}};
    static constexpr TextView doubled[] = {U"ed", U"ing", U"er", U"est", U"in'"};
    Words out = found(english_table(), w);
    if (const auto m = shortened.match(w)) {
        const Text first((*m)[1]);
        const auto i = special.find(w);
        out.push_back(i == special.end() ? first : i->second);
        add(out, found(english_table(), first));
        return out;
    }
    for (const Ending& e : endings) {
        if (!has_ending(w, e.end)) continue;
        const Text stem = w.substr(0, w.size() - e.end.size());
        if (stem.find_first_of(U"aeiouy") == stem.npos) continue;
        if (is_one_of(e.end, doubled) && stem.size() > 2 && stem.back() == stem[stem.size() - 2]) {      // stopped, falling
            const Text one = stem.substr(0, stem.size() - 1);
            add(out, is_one_of(stem.back(), U"lsz") ? Words{stem, one} : Words{one, stem});
        }
        for (const Text& base : e.bases) out.push_back(stem + base);
    }
    return out;
}

// ---------------------------------------------------------------- French
Words french(Text w) {
    static const Endings endings = endings_of(french_endings);
    static const Regex article(R"((?:[cdjlmnst]|qu|jusqu|lorsqu|puisqu)'(.+)\z)"), open_e(R"(è(.{1,2})\z)");
    Words out;
    if (const auto m = article.match(w)) {
        w = Text((*m)[1]);
        out.push_back(w);
    }
    add(out, found(french_table(), w));
    for (const Ending& e : endings) {
        if (!has_ending(w, e.end)) continue;
        const Text stem = w.substr(0, w.size() - e.end.size()), before = stem.substr(0, stem.size() - 1);
        Words stems = {stem};
        if (stem.ends_with(U'ç')) stems.push_back(before + U"c");
        if (stem.ends_with(U"ge")) stems.push_back(before);
        for (const TextView vowel : {U"e", U"é"}) {
            stems.push_back(open_e.replace(stem, [&](const Match& m) { return Text(vowel) + Text(m[1]); }));
        }
        if (stem.ends_with(U"ll") || stem.ends_with(U"tt")) stems.push_back(before);
        if (stem.ends_with(U'i')) stems.push_back(before + U"y");
        for (const Text& s : stems) {
            for (const Text& base : e.bases) out.push_back(s + base);
        }
    }
    return out;
}

// ---------------------------------------------------------------- Russian
constexpr TextView vowels = U"аеиоуыэюя", vowels_and_signs = U"аеиоуыэюяьй";

// The vowel that appears before the last letter: "отц(а)" -> "отец", "огн(я)" -> "огонь".
Words with_vowel(const Text& stem, TextView end) {
    if (stem.size() < 2 || is_one_of(stem.back(), vowels_and_signs) || is_one_of(stem[stem.size() - 2], vowels)) return {};
    Text root = stem.substr(0, stem.size() - 1);
    while (!root.empty() && is_one_of(root.back(), U"ьй")) root.pop_back();
    Words out;
    for (const char32_t vowel : {U'е', U'о'}) out.push_back(root + vowel + stem.back() + Text(end));
    return out;
}

Words russian_verb(const Text& w) {
    static const Endings endings = endings_of(russian_verbs);
    // The last letters of a stem before the change: "пишу" - "писать", "вижу" - "видеть", "люблю" - "любить".
    static const std::vector<std::pair<Text, Words>> changes = {
        {U"щ", {U"ст", U"ск", U"т"}}, {U"ш", {U"с", U"х"}}, {U"ж", {U"г", U"д", U"з", U"жд"}}, {U"ч", {U"к", U"т", U"ц"}},
        {U"бл", {U"б"}}, {U"пл", {U"п"}}, {U"вл", {U"в"}}, {U"мл", {U"м"}}, {U"фл", {U"ф"}}};
    static constexpr TextView changing[] = {U"у", U"ю", U"ешь", U"ет", U"ем", U"ете", U"ут", U"ют", U"и", U"я", U"й", U"йте",
                                            U"ющий", U"ющая", U"ющее", U"ющие", U"енный", U"енная", U"енное", U"енные",
                                            U"ен", U"ена", U"ено", U"ены"};
    static constexpr TextView hard[] = {U"у", U"ут", U"ла", U"ло", U"ли"}, second[] = {U"ешь", U"ет", U"ем", U"ете"},
                              past[] = {U"ла", U"ло", U"ли", U"л"};
    Words out;
    for (const Ending& e : endings) {
        if (!has_ending(w, e.end)) continue;
        const Text stem = w.substr(0, w.size() - e.end.size()), before = stem.substr(0, stem.size() - 1);
        for (const Text& base : e.bases) out.push_back(stem + base);
        if (is_one_of(e.end, changing)) {
            for (const auto& [now, old] : changes) {
                if (!stem.ends_with(now)) continue;
                for (const Text& letters : old) {
                    for (const TextView end : {U"ать", U"ить", U"еть", U"ти"}) {
                        out.push_back(stem.substr(0, stem.size() - now.size()) + letters + Text(end));
                    }
                }
            }
            if (is_one_of(stem.back(), U"ую") && is_one_of(e.end[0], U"юеийя")) {          // "рисую" - "рисовать"
                out.push_back(before + U"овать");
                out.push_back(before + U"евать");
            } else if (stem.back() == U'а' && is_one_of(e.end[0], U"юе")) {               // "встаю" - "вставать"
                out.push_back(stem + U"вать");
            }
        }
        if (is_one_of(e.end, hard) && is_one_of(stem.back(), U"кг")) out.push_back(before + U"чь");       // "пеку" - "печь"
        if (is_one_of(e.end, second) && is_one_of(stem.back(), U"жч")) out.push_back(before + U"чь");
        if (is_one_of(e.end, past)) {                                                    // "упал" - "упасть"
            out.push_back(stem + U"сть");
            out.push_back(stem + U"нуть");
        }
    }
    if (!is_one_of(w.back(), vowels_and_signs)) out.push_back(w + U"ти");                // "нес" - "нести"
    return out;
}

Words russian(const Text& w) {
    static const Endings nouns = endings_of(russian_nouns), adjectives = endings_of(russian_adjectives), shorts = endings_of(russian_short);
    Words out = found(russian_table(), w);
    // Reflexive verbs: "улыбнулась" - "улыбнуться".
    if (w.size() > 4 && (w.ends_with(U"ся") || w.ends_with(U"сь"))) {
        const Text verb = w.substr(0, w.size() - 2);
        Words verbs = russian_verb(verb);
        add(verbs, found(russian_table(), verb));
        std::erase_if(verbs, [](const Text& v) { return !ends_with_any(v, {U"ть", U"ти", U"чь"}); });
        for (const Text& v : verbs) out.push_back(v + U"ся");
        add(out, verbs);
        return out;
    }
    const char32_t last = w.back();
    for (const Ending& e : nouns) {
        if (!has_ending(w, e.end)) continue;
        const Text stem = w.substr(0, w.size() - e.end.size());
        for (const Text& base : e.bases) out.push_back(stem + base);
        if (e.gives(U"") || e.gives(U"ь")) add(out, with_vowel(stem, e.gives(U"") ? U"" : U"ь"));
    }
    if (!is_one_of(last, vowels)) {             // "книг" - "книга", "окон" - "окно"
        const Text base = is_one_of(last, U"ьй") ? w.substr(0, w.size() - 1) : w;
        static constexpr TextView ends[] = {U"а", U"о", U"я", U"е"};
        for (const TextView e : ends) out.push_back(base + Text(e));
        if (base.size() > 3 && is_one_of(base[base.size() - 2], U"ео")) {
            for (const TextView soft : {U"", U"ь"}) {
                for (const TextView e : ends) out.push_back(base.substr(0, base.size() - 2) + Text(soft) + base.back() + Text(e));
            }
        }
    }
    for (const Endings* table : {&adjectives, &shorts}) {
        for (const Ending& e : *table) {
            if (!has_ending(w, e.end)) continue;
            for (const Text& base : e.bases) out.push_back(w.substr(0, w.size() - e.end.size()) + base);
        }
    }
    if (w.size() > 3 && !is_one_of(last, vowels) && is_one_of(w[w.size() - 2], U"ео")) {     // "нужен" - "нужный"
        const Text stem = w.substr(0, w.size() - 2);
        out.push_back(stem + last + U"ый");
        out.push_back(stem + last + U"ий");
        out.push_back(stem + U"ь" + last + U"ый");
    }
    if (!is_one_of(last, vowels_and_signs)) {
        for (const TextView e : {U"ый", U"ий", U"ой"}) out.push_back(w + Text(e));
    }
    if (ends_with_any(w, {U"нна", U"нно", U"нны"})) out.push_back(w.substr(0, w.size() - 1) + U"ый");
    add(out, russian_verb(w));
    return out;
}

}  // namespace

Text word_key(TextView word) {
    Text plain;
    for (std::size_t i = 0; i < word.size(); ++i) {
        const char32_t c = word[i];
        if (c == 0x300 || c == 0x301) {
            // An accent is a mark of stress only after a Cyrillic letter: "e" with one is a letter of its own.
            if (i > 0 && (word[i - 1] < 0x400 || word[i - 1] > 0x4FF)) plain += c;
        } else if (!is_one_of(c, U"\u00ad\u200b\u200c\u200d\u2060\ufeff")) {
            plain += c;
        }
    }
    Text out;
    for (const char32_t c : from_utf8(fold(to_utf8(plain)))) {
        if (c == 0x153) {
            out += U"oe";
        } else {
            out += c == 0x2019 ? U'\'' : c == 0x2011 ? U'-' : c;
        }
    }
    return join(split_words(nfc(out)), U" ");
}

Script script_of(TextView text) {
    for (const char32_t c : text) {
        if (c >= 0x400 && c <= 0x4FF) return Script::cyrillic;
        if (c < 0x250 && is_alpha(c)) return Script::latin;
    }
    return Script::none;
}

std::vector<Text> irregular_forms(const Text& word) {
    Words out;
    for (const Table* table : {&english_table(), &french_table(), &russian_table()}) {
        for (const Text& base : found(*table, word)) out.push_back(word_key(base));
    }
    return out;
}

std::vector<Text> base_forms(const Text& word, std::string_view lang) {
    if (word.empty() || word.find(U' ') != word.npos) return {};
    Words out;
    for (const Text& w : lang == "en" ? english(word) : lang == "fr" ? french(word) : lang == "ru" ? russian(word) : Words()) {
        Text key = word_key(w);
        if (!key.empty() && key != word && std::find(out.begin(), out.end(), key) == out.end()) out.push_back(std::move(key));
    }
    return out;
}

}  // namespace dorli
