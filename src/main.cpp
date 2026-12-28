#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "commands.h"
#include "input_test.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

constexpr const char* usage =
    "Usage: dorli [FOLDER or FILE...]\n"
    "       dorli OPTION\n"
    "\n"
    "Opens the library. Folders are scanned for books, files are added.\n"
    "\n"
    "  -h, --help          show this help\n"
    "  -V, --version       show the version\n"
    "  --scan [FOLDER...]  add these folders to the library and look for books in all its folders\n"
    "  --add FILE...       add single files: books or ZIP archives with books\n"
    "  --find QUERY        show the books that match, for example: --find \"author:tolstoy -status:finished\"\n"
    "  --backup FILE.zip   save the cards of all the books, with notes, tags and places in the books\n"
    "  --backup-all FILE.zip   the same with the books themselves\n"
    "  --import PATH       add the cards of a backup, or of a folder with another library, to this library\n"
    "  --restore PATH      put a backup or another library in the place of this library, which is saved first\n"
    "  --input-test FILE   try the keyboard of this terminal; F2 saves the text into FILE\n";

int run(const std::vector<std::string>& args) {
    if (args.size() == 1 && (args[0] == "-V" || args[0] == "--version")) {
        std::cout << "dorli-cpp " << DORLI_VERSION << "\n";
        return 0;
    }
    if (args.empty() || !args[0].starts_with("-")) return dorli::open_windows(args);
    if (args.size() == 1 && (args[0] == "-h" || args[0] == "--help")) {
        std::cout << usage;
        return 0;
    }
    if (args.size() == 2 && args[0] == "--input-test") return dorli::input_test(args[1]);
    if (args.size() == 2 && args[0] == "--backup") return dorli::backup_command(args[1], false);
    if (args.size() == 2 && args[0] == "--backup-all") return dorli::backup_command(args[1], true);
    if (args.size() == 2 && args[0] == "--import") return dorli::import_command(args[1]);
    if (args.size() == 2 && args[0] == "--restore") return dorli::restore_command(args[1]);
    if (args[0] == "--scan") return dorli::scan_command({args.begin() + 1, args.end()});
    if (args.size() > 1 && args[0] == "--add") return dorli::add_command({args.begin() + 1, args.end()});
    if (args.size() == 2 && args[0] == "--find") return dorli::find_command(args[1]);
    std::cerr << usage;
    return 2;
}

int guarded(const std::vector<std::string>& args) {
    try {
        const int result = run(args);
        if (std::cout.flush()) return result;
        std::cerr << "dorli: not all of the output could be written\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "dorli: " << e.what() << "\n";
        return 1;
    }
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        std::string arg(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, arg.data(), size, nullptr, nullptr);
        arg.pop_back();
        args.push_back(std::move(arg));
    }
    const UINT code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
    const int result = guarded(args);
    std::cout.flush();
    SetConsoleOutputCP(code_page);
    return result;
}
#else
int main(int argc, char** argv) { return guarded({argv + 1, argv + argc}); }
#endif
