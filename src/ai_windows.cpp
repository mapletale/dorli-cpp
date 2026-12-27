// The windows for asking an AI about a book through the clipboard, see ai.h.
#include <algorithm>

#include "ai.h"
#include "app.h"
#include "card_window.h"
#include "text.h"
#include "translation.h"
#include "unicode.h"

namespace dorli {

// ids: the books that the user has chosen. The ids of the changed cards are gathered.
class Asker {
public:
    Asker(App& app, const std::vector<std::string>& ids) : app_(app), ui_(app.ui), ids_(ids) {}
    std::vector<std::string> changed;

    // Copies the request, then waits for the answer; the user can also bring it later.
    void ask() {
        const std::string title = tr("Ask an AI about the book");
        if (ids_.size() > max_asked_books) {
            return ui_.message(title, filled(tr("One request can hold up to %d books: with more, the answers get poor. Mark fewer books."), {max_asked_books}));
        }
        std::vector<Json> cards;
        for (const std::string& id : ids_) {
            if (auto card = app_.library.get(id)) cards.push_back(std::move(*card));
        }
        if (cards.empty()) return ui_.message(title, tr("The card cannot be read."), true);
        const std::string request = ai_request(cards, interface_language());
        const std::string name = cards.size() == 1 ? printable(card_text(cards[0], "title")) : filled(tr("Books: %d"), {cards.size()});
        window(title, name, request, ui_.copy(request), "");
    }

    // Takes the answer from the clipboard, or the text that came from the terminal.
    void answer(const std::optional<std::string>& text) {
        const std::string problem = take(text);
        if (!problem.empty()) window(tr("The answer of the AI"), "", "", false, problem);
    }

private:
    // Returns what is wrong with the text.
    std::string take(std::optional<std::string> text) {
        if (!text) text = ui_.desktop.paste();
        if (!text || is_blank(from_utf8(*text))) {
            return tr("The clipboard is empty or cannot be read here. Paste with the keys of your terminal, usually Ctrl+Shift+V or Cmd+V.");
        }
        try {
            save(ai_answers(*text));
        } catch (const NoAnswer& e) {
            return tr(e.what());
        }
        return "";
    }

    void window(const std::string& title, const std::string& name, const std::string& request, bool copied, std::string problem) {
        while (true) {
            const int room = std::max(10, std::min(66, ui_.width() - 8));
            std::vector<std::pair<std::string, Role>> lines;
            const auto add = [&](const std::string& text, Role role = Role::dialog) {
                for (std::string& l : wrapped(text, room)) lines.emplace_back(std::move(l), role);
            };
            if (request.empty()) {
                add(tr("Copy the whole answer of the AI and press Ctrl+V here."));
            } else {
                lines.emplace_back(shortened(name, room), Role::dialog_title);
                lines.emplace_back("", Role::dialog);
                add(copied ? tr("The request is copied.") : tr("The clipboard is not available here. F2 saves the request to a file: copy it from there."));
                add(tr("1. Paste it into any AI chat."));
                add(tr("2. Copy the whole answer."));
                add(tr("3. Come back and press Ctrl+V, here or later in the list of books."));
            }
            if (!problem.empty()) {
                lines.emplace_back("", Role::dialog);
                add(problem, Role::error);
            }
            const std::string hint = request.empty() ? tr("Ctrl+V - take the answer   Esc - back")
                                                     : tr("Ctrl+V - take the answer   F2 - save the request   Esc - later");
            int w = std::max(text_width(hint), text_width(title) + 4);
            for (const auto& [line, role] : lines) w = std::max(w, text_width(line));
            ui_.draw_background();
            const Ui::Box b = ui_.centered(w + 6, static_cast<int>(lines.size()) + 4);
            ui_.frame(b, title);
            for (int i = 0; i < std::min(static_cast<int>(lines.size()), b.h - 3); ++i) {
                const auto& [line, role] = lines[static_cast<std::size_t>(i)];
                ui_.put(b.x + 3, b.y + 1 + i, line, role, b.w - 6);
            }
            ui_.put(b.x + 3, b.y + b.h - 2, hint, Role::dialog_hot, b.w - 6);
            ui_.show();
            const Event e = ui_.read();
            const bool paste = e.type == Event::Type::paste;
            if (e.is("Esc")) return;
            if (e.is("F2") && !request.empty()) {
                if (const auto path = app_.ask_path(title, tr("request to an AI") + ".txt")) {
                    write_atomic(app_.disk(), *path, request);
                    app_.say(filled(tr("Saved: %s"), {printable(utf8_of(*path))}));
                }
            } else if (paste || e.is("C-v") || e.is("S-Ins") || e.is("Enter")) {
                problem = take(paste ? std::optional(e.text) : std::nullopt);
                if (problem.empty()) return;
            }
        }
    }

    // ---------------------------------------------------------- the answer
    // Shows every assessment and saves what the user chooses.
    void save(const AiAnswers& found) {
        std::map<std::string, std::string> refs;
        for (const auto& [id, row] : app_.library.rows()) refs[ai_ref(id)] = id;
        for (std::size_t n = 0; n < found.books.size(); ++n) {
            const Json& raw = found.books[n];
            const auto code = raw.find("id");
            const auto known = code != raw.end() && code->is_string() ? refs.find(to_utf8(lower(strip(from_utf8(code->get<std::string>()))))) : refs.end();
            const std::string id = known != refs.end() ? known->second : guess(raw);
            const auto card = id.empty() ? std::nullopt : app_.library.get(id);
            if (!card) continue;
            std::string title = shortened(printable(card_text(*card, "title")), 50);
            if (found.books.size() > 1) title = std::to_string(n + 1) + "/" + std::to_string(found.books.size()) + ": " + title;
            if (review(id, *card, raw, title, found.cut && n + 1 == found.books.size())) changed.push_back(id);
        }
    }

    // The AI has lost the code of the book: compares the titles and asks when in doubt.
    std::string guess(const Json& raw) {
        for (const std::string& id : ids_) {
            if (const auto card = app_.library.get(id); card && answer_is_about(raw, *card)) return id;
        }
        const std::string name = answer_name(raw).empty() ? "?" : printable(answer_name(raw)), title = tr("The answer of the AI");
        const auto card = ids_.size() == 1 ? app_.library.get(ids_[0]) : std::nullopt;
        if (!card) {
            ui_.message(title, filled(tr("The answer is about the book:\n%s\n\nSelect its line in the list and paste the answer again."), {name}));
            return "";
        }
        const bool same = ui_.confirm(title, filled(tr("The answer is about the book:\n%s\n\nThe selected book is:\n%s\n\nIs it the same book?"),
                                                    {name, printable(card_text(*card, "title"))}), false);
        return same ? ids_[0] : "";
    }

    struct Row {
        std::string field;
        Json value;
        bool on;
    };

    bool review(const std::string& id, const Json& card, const Json& raw, const std::string& title, bool cut) {
        const Json a = new_assessment(raw);
        if (a.empty()) {
            ui_.message(title, tr("The AI has not said anything about this book."));
            return false;
        }
        std::string notes;
        if (cut) notes += "! " + tr("The end of the answer is missing. Here is what has arrived.") + "\n";
        if (!answer_name(raw).empty() && raw.contains("title") && !answer_is_about(raw, card)) {
            notes += "! " + filled(tr("The AI calls this book: %s"), {printable(answer_name(raw))}) + "\n";
        }
        if (!ui_.view_text(title, notes + opinion_text(a), tr("Enter - choose what to save, Esc - do not save"), "Enter")) return false;
        const Json old = assessment_of(card);
        std::vector<Row> rows = {{"assessment", a, true}};
        const bool sure = a.value("knowledge", "") != "none";       // facts that are a guess are not saved unless asked
        for (auto& [field, value] : ai_offers(card, a)) rows.push_back({field, std::move(value), sure});
        bool saved = false;
        ui_.check_list(
            title,
            [&] {
                std::vector<Ui::Mark> out = {{">", tr("Save the marked fields")}};
                for (const Row& r : rows) {
                    std::string line;
                    if (r.field == "assessment") {
                        line = filled(tr("Assessment: %s"), {short_opinion(a)});
                        if (!old.empty()) line += "  (" + filled(tr("now: %s"), {short_opinion(old)}) + ")";
                    } else {
                        line = field_title(r.field) + ": " + (r.field == "tags" ? "+ " : "");
                        if (r.value.is_array()) {
                            for (std::size_t i = 0; i < r.value.size(); ++i) line += (i > 0 ? "; " : "") + r.value[i].get<std::string>();
                        } else {
                            line += r.value.get<std::string>();
                        }
                    }
                    out.push_back({r.on ? "√" : " ", shortened(printable(line), ui_.width() - 20)});
                }
                return out;
            },
            [&](std::size_t i) {
                if (i == 0) return saved = true;
                rows[i - 1].on = !rows[i - 1].on;
                return false;
            },
            {}, tr("Enter - on/off or save, Esc - back"));
        if (!saved || std::none_of(rows.begin(), rows.end(), [](const Row& r) { return r.on; })) return false;
        app_.library.update(id, [&](Json& data) {
            for (const Row& r : rows) {
                if (!r.on) continue;
                if (r.field == "assessment") {
                    data["assessment"] = r.value;
                } else if (r.field == "tags") {
                    add_tag(data, r.value.get<std::string>());
                } else {
                    set_card_value(data, r.field, r.value);
                }
            }
            return true;
        });
        return true;
    }

    App& app_;
    Ui& ui_;
    std::vector<std::string> ids_;
};

std::vector<std::string> App::ask_ai(const std::vector<std::string>& ids) {
    if (ids.empty()) return {};
    Asker asker(*this, ids);
    asker.ask();
    return ai_done(asker.changed);
}

std::vector<std::string> App::take_ai_answer(const std::vector<std::string>& ids, const std::optional<std::string>& text) {
    Asker asker(*this, ids);
    asker.answer(text);
    return ai_done(asker.changed);
}

std::vector<std::string> App::ai_done(const std::vector<std::string>& changed) {
    if (changed.empty()) return changed;
    library.commit();
    reload(changed.back());
    say(filled(tr("Changed cards: %d"), {changed.size()}));
    return changed;
}

}  // namespace dorli
