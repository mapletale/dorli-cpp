#include "online.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

#include "app.h"
#include "card_window.h"
#include "search.h"
#include "sources.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

namespace {

constexpr std::chrono::seconds patience{5};         // for the other sites, when something is found
const std::vector<std::string> found_fields = {"title", "authors", "series", "number", "year",
                                               "lang", "publisher", "isbn", "tags", "annotation"};

bool usable(const Source& s, const Settings& settings) {
    const auto& off = settings.sources_off;
    return std::find(off.begin(), off.end(), s.name) == off.end() && !(s.needs_key && settings.google_key.empty());
}

std::vector<const Source*> usable_sources(const Settings& settings) {
    std::vector<const Source*> out;
    for (const Source& s : sources()) {
        if (usable(s, settings)) out.push_back(&s);
    }
    return out;
}

std::string joined(const std::vector<std::string>& parts, std::string_view between) {
    std::string out;
    for (const std::string& p : parts) {
        if (!p.empty()) out += (out.empty() ? "" : std::string(between)) + p;
    }
    return out;
}

std::string short_line(std::string_view text, int w) { return clipped(to_utf8(join(split_words(from_utf8(text)), U" ")), std::max(0, w)); }

Json value_of(const Facts& f, const std::string& field) {
    const std::map<std::string, Json> all = {{"title", f.title}, {"authors", f.authors}, {"series", f.series}, {"number", f.number},
                                             {"year", f.year}, {"lang", f.lang}, {"publisher", f.publisher}, {"isbn", f.isbn},
                                             {"tags", f.tags}, {"annotation", f.annotation}};
    return all.at(field);
}

class Finder {
public:
    explicit Finder(App& app) : app_(app), ui_(app.ui) {}

    int run(const std::vector<std::string>& ids) {
        int changed = 0;
        const std::string title = tr("Find facts online");
        if (!allowed(title)) return 0;
        for (std::size_t n = 0; n < ids.size(); ++n) {
            const auto card = app_.library.get(ids[n]);
            if (!card) continue;
            many_ = ids.size() > 1;
            head_ = many_ ? filled(tr("Book %d of %d"), {n + 1, ids.size()}) : title;
            const Answer answer = book(ids[n], *card);
            if (answer == Answer::stop) break;
            changed += answer == Answer::changed;
        }
        return changed;
    }

private:
    enum class Answer { changed, same, stop };
    enum class Next { look, search, same, stop };

    bool allowed(const std::string& title) {
        asked_ = usable_sources(app_.settings);
        if (asked_.empty()) {
            if (!ui_.confirm(title, tr("All the sources are switched off. Choose the ones to use?"))) return false;
            choose_sources(app_);
            asked_ = usable_sources(app_.settings);
            if (asked_.empty()) return false;
        }
        if (app_.settings.online) return true;
        std::vector<std::string> names;
        for (const Source* s : asked_) names.push_back(s->name);
        if (!ui_.confirm(title, filled(tr("The title, the author and the ISBN of the book will be sent to: %s. Nothing else is sent, "
                                          "and only when you search. Continue?"),
                                       {joined(names, ", ")}))) {
            return false;
        }
        app_.settings.online = true;
        app_.save_settings();
        return true;
    }

    // A slow site does not hold up what the others have found. False if the user has pressed Esc.
    bool wait(const Search& search) {
        const auto start = std::chrono::steady_clock::now();
        return ui_.wait(
            head_, [&] { return filled(tr("Asking: %s"), {joined(search.left(), ", ")}); },
            [&] { return search.done() || (std::chrono::steady_clock::now() - start > patience && !search.results().empty()); });
    }

    Answer book(const std::string& id, const Json& card) {
        const auto authors = card_list(card, "authors");
        query_ = {card_text(card, "title"), authors.empty() ? "" : authors.front(), card_text(card, "isbn"), card_text(card, "year")};
        while (true) {
            const Search search(*app_.net, asked_, query_, app_.settings.google_key);
            if (!wait(search)) return many_ ? Answer::stop : Answer::same;
            const std::vector<Facts> results = search.results();
            if (results.empty() && !query_.isbn.empty() && !query_.title.empty()) {
                query_.isbn.clear();                // an old number or a wrong one: the title is enough
                continue;
            }
            std::vector<Search::Error> problems = search.errors();
            for (const std::string& name : search.left()) problems.emplace_back(name, to_translate("no answer"));
            std::size_t at = 0;
            while (true) {
                const Next next = choose(results, problems, at);
                if (next == Next::search) break;
                if (next != Next::look) return next == Next::stop ? Answer::stop : Answer::same;
                if (compare(id, card, with_details(results[at]))) return Answer::changed;
            }
        }
    }

    Facts with_details(const Facts& facts) {
        const Search more(*app_.net, facts);
        if (!wait(more)) return facts;
        if (const auto errors = more.errors(); !errors.empty()) {
            app_.say(filled(tr("The annotation did not arrive: %s"), {tr(errors.front().second)}), true);
        }
        const auto full = more.results();
        return full.empty() ? facts : full.front();
    }

    // at: the line that is selected, and the one that was chosen.
    Next choose(const std::vector<Facts>& results, const std::vector<Search::Error>& problems, std::size_t& at) {
        while (true) {
            const int w = ui_.width() - 14;
            std::vector<Ui::Item> items;
            for (const Facts& f : results) {
                const std::string about = "  (" + joined({f.year, f.publisher, f.lang, f.source}, ", ") + ")";
                items.push_back({short_line(joined({f.title, joined(f.authors, ", ")}, " - "), std::max(20, w - text_width(about))) + about});
            }
            items.push_back({tr("Change the search..."), true});
            if (many_) items.push_back({tr("Leave this book as it is"), true});
            std::string hint = results.empty() ? tr("Nothing was found") : tr("Enter - look closer, Esc - back");
            if (!problems.empty()) {
                hint.clear();
                for (const auto& [name, why] : problems) hint += (hint.empty() ? "" : "; ") + name + ": " + tr(why);
                hint = short_line(hint, w);
            }
            const auto i = ui_.choose(head_ + ": " + short_line(query_.title, 40), items, at, hint);
            if (!i) return Next::stop;
            at = *i;
            if (*i < results.size()) return Next::look;
            if (*i > results.size()) return Next::same;
            const auto got = ui_.form(head_, {{tr("Title") + ":", query_.title}, {tr("Author") + ":", query_.author}, {tr("ISBN") + ":", query_.isbn}}, 66);
            if (!got) continue;
            BookQuery fresh = query_;
            fresh.title = short_line((*got)[0], 1 << 20);
            fresh.author = short_line((*got)[1], 1 << 20);
            fresh.isbn = short_line((*got)[2], 1 << 20);
            if (fresh.title.empty() && fresh.isbn.empty()) continue;
            query_ = fresh;
            return Next::search;
        }
    }

    // The old and the new value of every field; the marked ones are saved.
    bool compare(const std::string& id, const Json& card, const Facts& facts) {
        struct Row {
            std::string field, old;
            Json fresh;
            bool on;
        };
        std::vector<Row> rows;
        for (const std::string& field : found_fields) {
            Json fresh = value_of(facts, field);
            const std::string old = field_text(card, field);
            if (field == "tags") {
                std::set<std::string> have;
                for (const char* f : {"tags", "genres"}) {
                    for (const std::string& t : card_list(card, f)) have.insert(fold(t));
                }
                Json tags = Json::array();
                for (const std::string& t : facts.tags) {
                    if (have.insert(fold(t)).second) tags.push_back(t);
                }
                fresh = tags;
            }
            const Json now = is_list_field(field) ? Json(card_list(card, field)) : Json(card_text(card, field));
            if (fresh.empty() || fresh == "" || fresh == now) continue;
            // What is already filled in changes only if the user wants it.
            rows.push_back({field, old, std::move(fresh), old.empty() || field == "tags"});
        }
        const std::string title = facts.source + ": " + short_line(facts.title, 40);
        if (rows.empty()) {
            ui_.message(title, tr("The card already has all of this."));
            return false;
        }
        bool saved = false;
        ui_.check_list(
            title,
            [&] {
                std::vector<Ui::Mark> out = {{">", tr("Save the marked fields")}};
                for (const Row& r : rows) {
                    std::string text = r.fresh.is_array() ? joined(r.fresh.get<std::vector<std::string>>(), "; ") : r.fresh.get<std::string>();
                    if (r.field == "tags") {
                        text = "+ " + text;
                    } else if (!r.old.empty()) {
                        text += "  (" + filled(tr("now: %s"), {short_line(r.old, 30)}) + ")";
                    }
                    out.push_back({r.on ? "√" : " ", short_line(printable(field_title(r.field) + ": " + text), ui_.width() - 20)});
                }
                return out;
            },
            [&](std::size_t i) {
                if (i == 0) return saved = true;
                rows[i - 1].on = !rows[i - 1].on;
                return false;
            },
            {}, tr("Enter - on/off or save, Esc - back"));
        if (!saved) return false;
        app_.library.update(id, [&](Json& data) {
            bool changed = false;
            for (const Row& r : rows) {
                if (!r.on) continue;
                if (r.field == "tags") {
                    for (const Json& t : r.fresh) changed = add_tag(data, t) || changed;
                } else {
                    set_card_value(data, r.field, r.fresh);
                    changed = true;
                }
            }
            return changed;
        });
        return true;
    }

    App& app_;
    Ui& ui_;
    std::vector<const Source*> asked_;
    BookQuery query_;
    std::string head_;
    bool many_ = false;
};

}  // namespace

int find_facts(App& app, const std::vector<std::string>& ids) { return Finder(app).run(ids); }

void choose_sources(App& app) {
    const auto& all = sources();
    app.ui.check_list(
        tr("Sources of facts"),
        [&] {
            std::vector<Ui::Mark> out;
            for (const Source& s : all) {
                const bool needs = s.needs_key && app.settings.google_key.empty();
                out.push_back({usable(s, app.settings) ? "√" : " ", s.name + (needs ? "  " + tr("(needs a free key)") : "")});
            }
            return out;
        },
        [&](std::size_t i) {
            const Source& s = all[i];
            auto& off = app.settings.sources_off;
            if (s.needs_key && app.settings.google_key.empty()) {
                const auto key = app.ui.prompt(s.name, tr("API key (made for free in Google Cloud Console):"), "", 66);
                const std::string text = key ? short_line(*key, 1 << 20) : "";
                if (text.empty()) return false;
                app.settings.google_key = text;
                std::erase(off, s.name);
            } else if (std::erase(off, s.name) == 0) {
                off.push_back(s.name);
            }
            app.save_settings();
            return false;
        },
        {}, tr("Enter - on/off, Esc - done"));
}

void App::find_online(const std::vector<std::string>& ids) {
    if (ids.empty()) return;
    const int changed = find_facts(*this, ids);
    library.commit();
    reload();
    if (changed) say(filled(tr("Changed cards: %d"), {changed}));
}

}  // namespace dorli
