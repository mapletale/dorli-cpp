#include "commands.h"

#include <csignal>
#include <iostream>
#include <optional>

#include "app.h"
#include "backup.h"
#include "books.h"
#include "scan.h"
#include "translation.h"

namespace dorli {

namespace {

// The name of a file as the system has it.
std::string shown_path(const std::string& path) {
#ifdef _WIN32
    return path;
#else
    return path_of(path).native();
#endif
}

int report(const Scanner& scanner) {
    for (const auto& p : scanner.problems) std::cerr << shown_path(p.path) << ": " << p.reason << "\n";
    for (const auto& c : scanner.changed) {
        std::cerr << shown_path(c.location.path) << ": the contents have changed; the card of \"" << c.title << "\" stays as it was\n";
    }
    std::cout << "New: " << scanner.added << ", back: " << scanner.restored << ", other files of known books: " << scanner.known
              << ", without a file: " << scanner.missing << ", problems: " << scanner.problems.size() << "\n";
    return scanner.problems.empty() && scanner.changed.empty() ? 0 : 1;
}

}  // namespace

int open_windows(const std::vector<std::string>& paths) {
    const Path file = settings_file();
    set_language(Settings::load(file).language);
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);          // a clipboard program may end before it has read everything
#endif
    Disk disk;
    std::optional<Library> library;
    try {
        library.emplace(disk, data_dir(), [](std::size_t done, std::size_t total) {
            if (total > 500) std::cerr << "\r" << filled(tr("Building the list of books: %d of %d"), {done, total}) << std::flush;
        });
    } catch (const LibraryError& e) {
        std::cerr << "dorli: " << tr(e.what()) << "\n";
        return 1;
    }
    Terminal terminal;
    SystemDesktop desktop;
    App(terminal, desktop, disk, *library, file, terminal_colors()).run(paths);
    return 0;
}

int scan_command(const std::vector<std::string>& folders) {
    Disk disk;
    Library library(disk, data_dir());
    for (const std::string& folder : folders) {
        std::error_code e;
        if (!std::filesystem::is_directory(path_of(folder), e)) {
            std::cerr << shown_path(folder) << ": there is no such folder\n";
            return 1;
        }
    }
    for (const std::string& folder : folders) library.set_folder({folder, true});
    if (library.folders().empty()) {
        std::cerr << "The library has no folders yet. Give one: dorli --scan FOLDER\n";
        return 1;
    }
    Scanner scanner(library);
    scanner.run();
    return report(scanner);
}

int add_command(const std::vector<std::string>& files) {
    Disk disk;
    Library library(disk, data_dir());
    Scanner scanner(library);
    for (const std::string& file : files) {
        try {
            scanner.add_file(path_of(file));
        } catch (const BookError& e) {
            scanner.problems.push_back({file, e.what()});
        }
    }
    return report(scanner);
}

int find_command(const std::string& query) {
    Disk disk;
    const Library library(disk, data_dir());
    for (const Row* row : library.find(query)) {
        std::cout << (row->authors.empty() ? "" : row->authors + " - ") << row->title;
        if (!row->series.empty()) std::cout << " (" << row->series << (row->number.empty() ? "" : " #" + row->number) << ")";
        std::cout << (row->missing ? " [no file]" : "") << "\n";
    }
    return 0;
}

namespace {

void report_dictionaries(std::size_t fresh, const std::vector<std::string>& failed) {
    for (const std::string& name : failed) std::cerr << name << ": the dictionary was not copied\n";
    if (fresh > 0) std::cout << "New dictionaries: " << fresh << "\n";
}

}  // namespace

int backup_command(const std::string& file, bool with_books) {
    Disk disk;
    Library library(disk, data_dir());
    const auto result = back_up(library, full_path(path_of(file)), {}, with_books);
    for (const std::string& name : result->unread) std::cerr << shown_path(name) << ": the card cannot be read\n";
    for (const std::string& title : result->missing) std::cerr << title << ": the file of the book is missing\n";
    report_dictionaries(0, result->dictionaries_left_out);
    if (with_books) std::cout << "Files of books: " << result->files << "\n";
    std::cout << "Books: " << result->books << ", written and checked: " << shown_path(file) << "\n";
    return result->unread.empty() ? 0 : 1;
}

namespace {

// The book folder for the files of an archive that has them.
Path folder_for(const Library& library, const OtherLibrary& other) {
    if (!other.with_files()) return {};
    return library.book_folder().empty() ? default_book_folder() : path_of(library.book_folder());
}

void report_files(std::size_t files, const std::vector<std::string>& missing, const Library& library) {
    for (const std::string& title : missing) std::cerr << title << ": the file of the book is not here and not in the backup\n";
    if (files > 0) std::cout << "Files of books: " << files << ", in " << shown_path(library.book_folder()) << "\n";
}

}  // namespace

int import_command(const std::string& path) {
    Disk disk;
    Library library(disk, data_dir());
    OtherLibrary other(path_of(path), library);
    const ImportResult result = import_cards(library, other, {}, folder_for(library, other));
    for (const std::string& id : result.unread) std::cerr << id << ".json: the card is damaged\n";
    std::cout << "New: " << result.fresh << ", joined with the cards here: " << result.changed << ", the same: " << result.same
              << ", removed here before: " << result.removed << ", damaged: " << result.unread.size() << "\n";
    report_files(result.files, result.missing, library);
    report_dictionaries(result.dictionaries.fresh, result.dictionaries.failed);
    if (!result.saved.empty()) std::cout << "The library as it was: " << shown_path(utf8_of(result.saved)) << "\n";
    return result.unread.empty() ? 0 : 1;
}

int restore_command(const std::string& path) {
    Disk disk;
    Library library(disk, data_dir());
    OtherLibrary other(path_of(path), library);
    const RestoreResult result = *restore_cards(library, other, {}, folder_for(library, other));
    std::cout << "Books: " << library.rows().size() << "\n";
    report_files(result.files, result.missing, library);
    report_dictionaries(result.dictionaries.fresh, result.dictionaries.failed);
    if (!result.saved.empty()) std::cout << "The library as it was: " << shown_path(utf8_of(result.saved)) << "\n";
    return 0;
}

}  // namespace dorli
