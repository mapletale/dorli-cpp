// The dialog that chooses a file or a folder.
#include <algorithm>
#include <cstdio>
#include <tuple>

#include "search.h"
#include "text.h"
#include "times.h"
#include "translation.h"
#include "ui.h"
#include "unicode.h"

namespace dorli {

namespace {

namespace fs = std::filesystem;

struct Entry {
    std::string name;           // "." is the folder itself, ".." the one above
    Path path;
    bool folder = false;
    FileStamp stamp;
};

std::string size_text(std::int64_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    double n = static_cast<double>(bytes);
    const char* unit = "";
    for (const char* u : {"K", "M", "G", "T"}) {
        n /= 1024;
        unit = u;
        if (n < 1024) break;
    }
    char out[32];
    return std::string(out, static_cast<std::size_t>(std::snprintf(out, sizeof out, "%.1f %s", n, unit)));
}

std::vector<Entry> entries_of(const Path& folder, bool folders, bool top, const std::function<bool(const std::string&)>& accept) {
    std::vector<Entry> out;
    std::error_code e;
    for (fs::directory_iterator i(folder, e), end; !e && i != end; i.increment(e)) {
        Entry x{utf8_of(i->path().filename()), i->path(), false, {}};
        std::error_code unknown;
        x.folder = i->is_directory(unknown);
        if (folders ? !x.folder : !x.folder && accept && !accept(x.name)) continue;
        try {
            x.stamp = file_stamp(x.path);
        } catch (const DiskError&) {            // a link that leads nowhere
        }
        out.push_back(std::move(x));
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
        const auto key = [](const Entry& x) { return std::tuple(!x.folder, x.name.starts_with("."), fold(x.name), x.name); };
        return key(a) < key(b);
    });
    const bool root = folder.parent_path() == folder;
    if (root) {
        for (const Path& d : drives()) {
            if (d != folder) out.push_back({utf8_of(d), d, true, {}});
        }
    } else if (!top) {
        out.insert(out.begin(), {"..", folder.parent_path(), true, {}});
    }
    if (folders) out.insert(out.begin(), {".", folder, true, {}});
    return out;
}

// "~/Books" -> the folder of the user
Path typed_path(const std::string& text, const Path& folder) {
    if (text == "~" || text.starts_with("~/") || text.starts_with("~\\")) {
        return full_path(home_dir() / path_of(std::string_view(text).substr(std::min<std::size_t>(2, text.size()))));
    }
    return full_path(folder / path_of(text));
}

std::string trimmed(const std::string& text) { return to_utf8(strip(from_utf8(text))); }

}  // namespace

std::optional<Path> Ui::choose_file(const std::string& title, const Path& start, bool folders,
                                    const std::function<bool(const std::string&)>& accept) {
    std::error_code e;
    const auto allowed = [&](const Path& path) {
        const Path inside = path.lexically_relative(top_folder);
        return top_folder.empty() || (!inside.empty() && *inside.begin() != "..");
    };
    Path folder = full_path(start.empty() || !fs::is_directory(start, e) ? home_dir() : start);
    if (!allowed(folder)) folder = top_folder;
    TextField name = field(TextField::Lines::one, "");
    std::vector<Entry> all;
    int at = 0, top = 0;
    std::string before;
    // from: the folder that the user comes from is selected.
    const auto go = [&](const Path& to, const Path& from = {}) {
        folder = to;
        name.set("");
        before.clear();
        all = entries_of(folder, folders, folder == top_folder, accept);
        at = top = 0;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!from.empty() && all[i].path == from) at = static_cast<int>(i);
        }
    };
    go(folder);
    while (true) {
        // A part of a name chooses among the files; a path is only gone to.
        const std::string text = trimmed(name.text());
        const std::string word = text.find_first_of("/\\") == text.npos ? fold(text) : "";
        std::vector<const Entry*> seen;
        int first = -1, found = -1;         // that begins with the word, that has it anywhere
        for (const Entry& x : all) {
            const std::string folded = fold(x.name);
            if (!word.empty() && x.name != "." && x.name != ".." && folded.find(word) == folded.npos) continue;
            const int n = static_cast<int>(seen.size());
            if (first < 0 && folded.starts_with(word)) first = n;
            if (found < 0 && x.name != "." && x.name != "..") found = n;
            seen.push_back(&x);
        }
        const int total = static_cast<int>(seen.size());
        if (word != before && !word.empty() && found >= 0) at = first >= 0 ? first : found;
        before = word;
        at = std::clamp(at, 0, std::max(0, total - 1));

        draw_background();
        const Box b = centered(std::min(std::max(70, width() * 2 / 3), width() - 4), height() - 4);
        frame(b, title);
        put(b.x + 2, b.y + 1, clipped_left(printable(utf8_of(folder)), b.w - 4), Role::dialog_title, b.w - 4);
        const int label = put(b.x + 2, b.y + 2, tr("Name:"), Role::dialog, b.w - 4) + 1;
        const Border& line = palette.border;
        put(b.x, b.y + 3, std::string(line.left_tee) + repeated("─", b.w - 2) + std::string(line.right_tee), Role::dialog_border, b.w);
        const int rows = std::max(1, b.h - 6);
        top = std::max({at - rows + 1, std::min(top, at), 0});
        for (int i = 0; i < rows && top + i < total; ++i) {
            const Entry& x = *seen[static_cast<std::size_t>(top + i)];
            const bool active = top + i == at;
            const Role role = x.folder ? (active ? Role::folder_selected : Role::folder)
                                       : (active ? Role::list_selected : Role::dialog);
            std::string about = x.name == "." ? "" : x.name == ".." ? tr("<UP>") : x.folder ? tr("<DIR>") : size_text(x.stamp.size);
            if (x.stamp.time != 0 && b.w >= 50) about += "  " + local_time(x.stamp.time);
            const std::string shown = x.name == "." ? tr(". (choose this folder)") : printable(x.name) + (x.folder && x.name.back() != '\\' ? "/" : "");
            fill(b.x + 1, b.y + 4 + i, b.w - 2, role);
            const int side = text_width(about);
            put(b.x + 2, b.y + 4 + i, shown, role, b.w - 6 - side);
            put(b.x + b.w - 2 - side, b.y + 4 + i, about, role);
        }
        scroll_bar(b.x + b.w - 1, b.y + 4, rows, top, total);
        put(b.x + 2, b.y + b.h - 2, tr("Enter - open  Backspace - up  Esc - cancel  ~ - home"), Role::dialog_hot, b.w - 4);
        name.draw(screen, b.x + 2 + label, b.y + 2, std::max(2, b.w - 4 - label), 1, palette[Role::input_active]);
        show();

        const Event event = read();
        const auto up = [&] {
            if (folder != top_folder && folder.parent_path() != folder) go(folder.parent_path(), folder);
        };
        const auto open = [&]() -> std::optional<Path> {
            const Entry x = *seen[static_cast<std::size_t>(at)];
            if (x.name == "." || !x.folder) return x.path;
            if (x.name == "..") {
                up();
            } else {
                go(full_path(x.path));
            }
            return std::nullopt;
        };
        if (event.is("Esc")) return std::nullopt;
        if (event.is("Enter")) {
            const bool chosen = total > 0 && (text.empty() || (!word.empty() && fold(seen[static_cast<std::size_t>(at)]->name) == word));
            if (!text.empty() && !chosen) {
                const Path path = typed_path(text, folder);
                if (allowed(path) && fs::is_directory(path, e)) {
                    go(path);
                    continue;
                }
                if (allowed(path) && !folders && fs::exists(path, e)) return path;
                // Not a path, but a part of a name that is on the list.
                if (word.empty() || found < 0) {
                    message(title, filled(tr("Not found: %s"), {printable(utf8_of(path))}));
                    continue;
                }
            }
            if (total == 0) continue;
            if (auto out = open()) return out;
        } else if (event.is("Up") || event.is("Down")) {
            at += event.is("Down") ? 1 : -1;
        } else if (event.is("PgUp") || event.is("PgDn")) {
            at += event.is("PgDn") ? rows : -rows;
        } else if (event.is("C-Home") || event.is("C-End")) {
            at = event.is("C-Home") ? 0 : total - 1;
        } else if (event.is("Backspace") && name.text().empty()) {
            up();
        } else if (event.is("~") && name.text().empty()) {
            if (top_folder.empty()) go(full_path(home_dir()));
        } else if (event.is("Tab")) {
            if (total > 0) name.set(seen[static_cast<std::size_t>(at)]->name);
        } else if (const int n = wheel(event)) {
            at += n;
        } else if (clicked(event)) {
            const int i = top + event.mouse.y - b.y - 4;
            if (name.click(event.mouse.x, event.mouse.y) || event.mouse.y < b.y + 4 || event.mouse.y >= b.y + 4 + rows || i >= total ||
                event.mouse.x <= b.x || event.mouse.x >= b.x + b.w - 1) {
                continue;
            }
            at = i;
            if (is_double("file " + utf8_of(folder) + "\n" + std::to_string(i))) {
                if (auto out = open()) return out;
            }
        } else {
            name.handle(event);
        }
    }
}

}  // namespace dorli
