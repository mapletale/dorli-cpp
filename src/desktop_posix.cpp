#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <vector>

#include "desktop.h"

extern char** environ;

namespace dorli {

namespace {

using Command = std::vector<std::string>;
using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds patience{1000};     // for a clipboard program

struct Pipe {
    std::array<int, 2> ends{-1, -1};
    Pipe() {
        if (::pipe(ends.data()) != 0) ends = {-1, -1};
        for (const int fd : ends) {
            if (fd >= 0) fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
    }
    ~Pipe() {
        close(0);
        close(1);
    }
    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;
    void close(std::size_t i) {
        if (ends[i] >= 0) ::close(ends[i]);
        ends[i] = -1;
    }
};

// Starts a program away from the terminal. in, out: its ends of pipes, or -1 for nothing. Returns -1 on failure.
pid_t start(const Command& command, int in, int out) {
    std::vector<char*> args;
    for (const std::string& a : command) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attributes;
    posix_spawn_file_actions_init(&files);
    posix_spawnattr_init(&attributes);
    const auto connect = [&](int fd, int to, int mode) {
        if (fd >= 0) {
            posix_spawn_file_actions_adddup2(&files, fd, to);
        } else {
            posix_spawn_file_actions_addopen(&files, to, "/dev/null", mode, 0);
        }
    };
    connect(in, STDIN_FILENO, O_RDONLY);
    connect(out, STDOUT_FILENO, O_WRONLY);
    connect(-1, STDERR_FILENO, O_WRONLY);
    short flags = POSIX_SPAWN_SETSIGDEF;
#ifdef POSIX_SPAWN_SETSID
    flags = static_cast<short>(flags | POSIX_SPAWN_SETSID);     // it does not end with the terminal
#endif
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, flags);
    pid_t pid = -1;
    if (posix_spawnp(&pid, args[0], &files, &attributes, args.data(), environ) != 0) pid = -1;
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attributes);
    return pid;
}

int left(Clock::time_point end) {
    return static_cast<int>(
        std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count()));
}

// Gives the program the input and takes its output. False if it fails or does not end in time.
bool run(const Command& command, const std::string* input, std::string* output) {
    Pipe to, from;
    const pid_t pid = start(command, input ? to.ends[0] : -1, output ? from.ends[1] : -1);
    if (pid < 0) return false;
    to.close(0);
    from.close(1);
    if (!input) to.close(1);
    if (!output) from.close(0);
    const auto end = Clock::now() + patience;
    if (to.ends[1] >= 0) fcntl(to.ends[1], F_SETFL, O_NONBLOCK);
    std::size_t sent = 0;
    while ((to.ends[1] >= 0 || from.ends[0] >= 0) && left(end) > 0) {
        std::array<pollfd, 2> wait = {{{to.ends[1], POLLOUT, 0}, {from.ends[0], POLLIN, 0}}};
        if (::poll(wait.data(), wait.size(), left(end)) < 0 && errno != EINTR) break;
        if (wait[0].revents != 0) {
            const ssize_t n = ::write(to.ends[1], input->data() + sent, input->size() - sent);
            if (n > 0) sent += static_cast<std::size_t>(n);
            if (sent == input->size() || (n < 0 && errno != EAGAIN && errno != EINTR)) to.close(1);
        }
        if (wait[1].revents != 0) {
            std::array<char, 16384> data;
            const ssize_t n = ::read(from.ends[0], data.data(), data.size());
            if (n > 0) {
                output->append(data.data(), static_cast<std::size_t>(n));
            } else if (n == 0 || errno != EINTR) {
                from.close(0);
            }
        }
    }
    int status = 0;
    pid_t done = 0;
    while ((done = ::waitpid(pid, &status, WNOHANG)) == 0 && left(end) > 0) ::usleep(2000);
    if (done == 0) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, &status, 0);
        return false;
    }
    return done == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0 && (!input || sent == input->size());
}

bool has(const char* variable) { return !environment(variable).empty(); }

}  // namespace

bool SystemDesktop::open(const Path& file) {
    static std::vector<pid_t> children;         // the ones that have ended are let go at the next call
    std::erase_if(children, [](pid_t p) { return ::waitpid(p, nullptr, WNOHANG) != 0; });
#ifdef __APPLE__
    const char* program = "open";
#else
    // ssh or the Linux console: a program of the terminal would spoil the picture.
    if (!has("DISPLAY") && !has("WAYLAND_DISPLAY")) return false;
    const char* program = "xdg-open";
#endif
    const pid_t pid = start({program, full_path(file).native()}, -1, -1);
    if (pid < 0) return false;
    children.push_back(pid);
    return true;
}

bool SystemDesktop::copy(const std::string& text) {
#ifdef __APPLE__
    if (run({"pbcopy"}, &text, nullptr)) return true;
#endif
    if (has("WAYLAND_DISPLAY") && run({"wl-copy"}, &text, nullptr)) return true;
    return has("DISPLAY") && (run({"xclip", "-selection", "clipboard", "-in"}, &text, nullptr) ||
                              run({"xsel", "--clipboard", "--input"}, &text, nullptr));
}

std::optional<std::string> SystemDesktop::paste() {
    std::vector<Command> commands;
#ifdef __APPLE__
    commands.push_back({"pbpaste"});
#endif
    if (has("WAYLAND_DISPLAY")) commands.push_back({"wl-paste", "--no-newline"});
    if (has("DISPLAY")) {
        commands.push_back({"xclip", "-selection", "clipboard", "-out"});
        commands.push_back({"xsel", "--clipboard", "--output"});
    }
    for (const Command& c : commands) {
        std::string out;
        if (run(c, nullptr, &out)) return out;
    }
    return std::nullopt;
}

}  // namespace dorli
