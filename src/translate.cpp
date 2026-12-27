#include "translate.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <set>

#include "app.h"
#include "dictionaries.h"
#include "notes.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"
#include "wordforms.h"

namespace dorli {

namespace {

constexpr std::size_t most_words = 8;       // of a phrase that are looked up one by one if there is no such phrase
constexpr std::size_t most_similar = 60;

std::string one_line(std::string_view text) { return to_utf8(join(split_words(from_utf8(text)), U" ")); }

Path folder_of(const App& app) { return app.library.cards().root() / "dictionaries"; }

bool is_off(const App& app, const Dictionary& d) {
    const auto& off = app.settings.dictionaries_off;
    return std::find(off.begin(), off.end(), d.id) != off.end();
}

std::vector<Dictionary> enabled(const App& app) {
    std::vector<Dictionary> out = dictionaries_in(folder_of(app)).good;
    std::erase_if(out, [&](const Dictionary& d) { return is_off(app, d); });
    return out;
}

struct Found {
    std::string dictionary;
    Article article;
};

std::vector<Found> look_up(const std::vector<Dictionary>& all, const std::vector<std::string>& words, const std::string& lang) {
    std::vector<Found> out;
    for (const std::string& word : words) {
        for (const Dictionary& d : all) {
            try {
                for (Article& a : d.look_up(word, lang)) out.push_back({d.name, std::move(a)});
            } catch (const DictError& e) {
                out.push_back({d.name, {word, tr(e.what())}});
            }
        }
    }
    return out;
}

// A word, a phrase, or the words of a phrase that is not in the dictionaries.
std::vector<Found> articles(const App& app, const std::string& text, const std::string& lang) {
    const auto all = enabled(app);
    std::vector<Found> out = look_up(all, {text}, lang);
    if (!out.empty() || text.find(' ') == text.npos) return out;
    const Text wide = from_utf8(text);
    std::vector<std::string> words;
    for (const auto& [from, to] : words_of(wide)) {
        const auto [a, b] = core_of(wide, from, to);
        std::string word = to_utf8(TextView(wide).substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a)));
        if (words.size() < most_words && std::find(words.begin(), words.end(), word) == words.end()) words.push_back(std::move(word));
    }
    return look_up(all, words, lang);
}

std::string as_text(const std::vector<Found>& found) {
    const bool several = std::any_of(found.begin(), found.end(), [&](const Found& f) { return f.dictionary != found[0].dictionary; });
    std::string out, before_word, before_first;
    const std::string* last = nullptr;
    for (const Found& f : found) {
        const bool same = last && *last == f.dictionary;
        if (!same && several) {
            out += std::string(out.empty() ? "" : "\n\n") + "## " + printable(f.dictionary);
        } else if (!out.empty()) {
            out += "\n";
        }
        last = &f.dictionary;
        std::string text = f.article.text;
        const std::size_t end = text.find('\n');
        const std::string first = text.substr(0, end);
        if (same && f.article.word == before_word && first == before_first && end != text.npos) {
            text = text.substr(end + 1);        // the next part of speech: the word and its sound are above
        } else if (!word_key(from_utf8(first)).starts_with(word_key(from_utf8(f.article.word)))) {
            out += (out.empty() ? "" : "\n") + std::string(several ? "" : "## ") + f.article.word;
        }
        before_word = f.article.word;
        before_first = first;
        out += (out.empty() ? "" : "\n") + text;
    }
    return out;
}

std::string ask_word(App& app, const std::string& now) {
    return one_line(app.ui.prompt(tr("Translation"), tr("Word or phrase:"), now, 56).value_or(""));
}

// Offers the words that look alike. Returns the next word to look up, or an empty text.
std::string not_found(App& app, const std::string& text) {
    std::vector<std::string> near;
    if (text.find(' ') == text.npos) {
        for (const Dictionary& d : enabled(app)) {
            try {
                for (std::string& w : d.similar(text)) {
                    if (std::find(near.begin(), near.end(), w) == near.end()) near.push_back(std::move(w));
                }
            } catch (const DictError&) {        // the search has told about it
            }
        }
    }
    if (near.empty()) {
        const int what = app.ui.ask(tr("Translation"), filled(tr("Not found: %s"), {clipped(text, 200)}),
                                    {to_translate("&Another word"), to_translate("C&lose")}, 1);
        return what == 0 ? ask_word(app, text) : "";
    }
    if (near.size() > most_similar) near.resize(most_similar);
    std::vector<Ui::Item> items;
    for (const std::string& w : near) items.push_back({printable(w)});
    items.push_back({tr("Another word..."), true});
    const auto i = app.ui.choose(filled(tr("Not found: %s"), {clipped(text, 30)}), items, 0, tr("Similar words. Enter - open, Esc - close"));
    return !i ? "" : *i < near.size() ? near[*i] : ask_word(app, text);
}

// Is there a dictionary? If not, offers to get one.
bool is_ready(App& app) {
    if (!enabled(app).empty()) return true;
    const auto have = dictionaries_in(folder_of(app)).good;
    if (have.empty()) {
        if (app.ui.confirm(tr("Translation"), tr("There are no dictionaries yet. Choose one now? They are free and work without the internet."))) {
            show_dictionaries(app);
        }
        return !enabled(app).empty();
    }
    std::string names;
    for (const Dictionary& d : have) names += "\n" + printable(d.name);
    if (!app.ui.confirm(tr("Translation"), tr("All your dictionaries are switched off. Switch them on?") + "\n" + names)) return false;
    for (const Dictionary& d : have) std::erase(app.settings.dictionaries_off, d.id);
    app.save_settings();
    return true;
}

// ---------------------------------------------------------------- the list of the dictionaries
std::string languages_of(const std::string& source, const std::string& target) {
    return source.empty() || target.empty() ? "" : language_name(source) + " - " + language_name(target);
}

class DictionaryList {
public:
    explicit DictionaryList(App& app) : app_(app), ui_(app.ui), title_(tr("Dictionaries")) {}

    void run() {
        std::size_t at = 0;
        while (true) {
            const Dictionaries all = dictionaries_in(folder_of(app_));
            std::vector<Ui::Item> items;
            for (const Dictionary& d : all.good) items.push_back({(is_off(app_, d) ? "   " : "√  ") + printable(d.name) + "  (" + about(d) + ")"});
            for (const auto& [file, why] : all.bad) items.push_back({"!  " + printable(utf8_of(file)) + ": " + tr(why)});
            const std::size_t count = items.size();
            items.push_back({tr("Download from FreeDict..."), true});
            items.push_back({tr("Add from a file..."), true});
            const auto i = ui_.choose(title_, items, std::min(at, items.size() - 1), tr("Enter - open, Esc - back"));
            if (!i) return;
            at = *i;
            if (at >= count) {
                at == count ? download_one() : from_file();
                const Dictionaries now = dictionaries_in(folder_of(app_));
                at = at - count + now.good.size() + now.bad.size();     // the list may have grown
            } else if (at < all.good.size()) {
                open(all.good[at]);
            } else {
                const Path& file = all.bad[at - all.good.size()].first;
                if (ui_.confirm(printable(utf8_of(file)), tr("Delete this dictionary?"), false)) remove(folder_of(app_) / file);
            }
        }
    }

private:
    static std::string about(const Dictionary& d) {
        const std::string pair = languages_of(d.source, d.target);
        return pair + (pair.empty() ? "" : ", ") + filled(tr("%d words"), {d.words});
    }

    void remove(const Path& file) {
        std::error_code e;
        std::filesystem::remove(file, e);
        if (e) throw DiskError(e, file);
    }

    // The first line, which a second Enter chooses, does no harm.
    void open(const Dictionary& d) {
        enum { on, off, word, info, drop };
        const bool now_off = is_off(app_, d);
        std::vector<std::pair<std::string, int>> all;
        if (now_off) {
            all = {{tr("Switch on"), on}, {tr("About the dictionary..."), info}};
        } else {
            all = {{tr("Look up a word..."), word}, {tr("About the dictionary..."), info}, {tr("Switch off"), off}};
        }
        all.emplace_back(tr("Delete..."), drop);
        std::vector<Ui::Item> items;
        for (const auto& [text, what] : all) items.push_back({text});
        const std::string name = printable(d.name);
        const auto i = ui_.choose(name, items, 0, tr("Enter - choose, Esc - back"));
        if (!i) return;
        switch (all[*i].second) {
            case on: std::erase(app_.settings.dictionaries_off, d.id); return app_.save_settings();
            case off: app_.settings.dictionaries_off.push_back(d.id); return app_.save_settings();
            case word: return translate(app_, "");
            case info: ui_.view_text(name, about(d) + (d.about.empty() ? "" : "\n\n" + printable(d.about))); return;
            default:
                if (!ui_.confirm(name, tr("Delete this dictionary?"), false)) return;
                remove(d.file);
                std::erase(app_.settings.dictionaries_off, d.id);
                app_.save_settings();
        }
    }

    void from_file() {
        const auto file = app_.ask_file(tr("Dictionary: StarDict, DSL, dictd or an archive"), is_dictionary_file);
        if (!file) return;
        add(printable(utf8_of(file->filename())),
            [&](Disk& disk, const WordProgress& progress) { return add_dictionary(disk, folder_of(app_), *file, progress); });
    }

    template <class Work>
    void add(const std::string& name, const Work& work) {
        ui_.progress(title_, tr("Reading the dictionary..."), 0, 1);
        auto drawn = std::chrono::steady_clock::now();
        try {
            const Dictionary d = work(app_.disk(), [&](std::size_t done, std::size_t total) {
                if (std::chrono::steady_clock::now() - drawn < std::chrono::milliseconds(100)) return true;
                ui_.progress(title_, name, done, total);
                drawn = std::chrono::steady_clock::now();
                const auto e = ui_.poll();
                return !(e && e->is("Esc"));
            });
            std::erase(app_.settings.dictionaries_off, d.id);
            app_.save_settings();
            ui_.message(title_, filled(tr("The dictionary is added: %s"), {printable(d.name)}) + "\n" + about(d) + "\n\n" +
                                    tr("In a book: Enter shows the cursor, T translates the word."));
        } catch (const Stopped&) {
        } catch (const DictError& e) {
            ui_.message(title_, name + "\n" + tr(e.what()), true);
        }
    }

    void download_one() {
        std::vector<FreeDictionary> found;
        try {
            Task task([&](const std::atomic<bool>& stop) { found = free_dictionaries(*app_.net, stop); });
            if (!ui_.wait(title_, [] { return filled(tr("Asking: %s"), {"freedict.org"}); }, [&] { return task.done(); })) return;
            task.result();
        } catch (const NetError& e) {
            return ui_.message(title_, "freedict.org: " + tr(e.what()), true);
        }
        // The language of the interface may not be the language of the reader.
        const std::set<std::string> own = {interface_language(), system_language()};
        std::set<std::string> mine = own;
        for (const auto& [id, row] : app_.library.rows()) mine.insert(row.lang);
        const auto rank = [&](const FreeDictionary& d) {
            const std::string a = language_code(d.source), b = language_code(d.target);
            // An unknown language is empty here, and so may be that of a book.
            if (a.empty() || b.empty()) return std::pair<std::int64_t, std::int64_t>(1, -d.words);
            return std::pair<std::int64_t, std::int64_t>(-(own.contains(b) * 2 + mine.contains(a) + mine.contains(b)), -d.words);
        };
        std::stable_sort(found.begin(), found.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
        int wide = 0;
        for (const FreeDictionary& d : found) wide = std::max(wide, text_width(languages_of(d.source, d.target)));
        std::vector<Ui::Item> items;
        for (const FreeDictionary& d : found) {
            const std::string pair = printable(languages_of(d.source, d.target));
            items.push_back({pair + std::string(static_cast<std::size_t>(std::max(0, wide - text_width(pair))), ' ') + "  " + filled(tr("%d words"), {d.words}) +
                             ", " + size_text(d.size)});
        }
        const auto i = ui_.choose(tr("Free dictionaries of the FreeDict project"), items, 0, tr("Letters - filter, Enter - download"), true);
        if (i) get(found[*i]);
    }

    void get(const FreeDictionary& d) {
        const std::string name = languages_of(d.source, d.target);
        std::string archive;
        try {
            std::atomic<std::int64_t> here = 0, all = d.size;
            Task task([&](const std::atomic<bool>& stop) {
                archive = download(*app_.net, d, stop, [&](std::uint64_t done, std::uint64_t total) {
                    here = static_cast<std::int64_t>(done);
                    if (total) all = static_cast<std::int64_t>(total);
                });
            });
            if (!ui_.wait(title_, [&] { return name + ": " + size_text(here) + " / " + size_text(all); }, [&] { return task.done(); })) return;
            task.result();
        } catch (const NetError& e) {
            return ui_.message(title_, name + ": " + tr(e.what()), true);
        }
        const std::string file = "freedict-" + d.id + (d.url.ends_with(".zip") ? ".zip" : ".tar");
        add(name, [&](Disk& disk, const WordProgress& progress) {
            return add_dictionary(disk, folder_of(app_), file, std::move(archive), progress,
                                  {"FreeDict: " + name, language_code(d.source), language_code(d.target)});
        });
    }

    App& app_;
    Ui& ui_;
    std::string title_;
};

}  // namespace

void translate(App& app, std::string text, const std::string& lang, std::optional<int> row) {
    if (!is_ready(app)) return;
    text = one_line(text);
    if (text.empty()) text = ask_word(app, "");
    while (!text.empty()) {
        const auto found = articles(app, text, lang);
        if (found.empty()) {
            text = not_found(app, text);
        } else if (app.ui.view_text(clipped(printable(text), 40), printable(as_text(found)), tr("T - another word, Esc - close"), "t", row)) {
            text = ask_word(app, text);
        } else {
            return;
        }
    }
}

void show_dictionaries(App& app) { DictionaryList(app).run(); }

}  // namespace dorli
