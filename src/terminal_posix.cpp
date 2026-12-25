#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <optional>

#include "terminal.h"

namespace dorli {

namespace {

int signal_pipe[2] = {-1, -1};

// Only writes the number of the signal into a pipe; everything else happens in read().
extern "C" void on_signal(int number) {
    const int saved = errno;
    const auto byte = static_cast<unsigned char>(number);
    [[maybe_unused]] const ssize_t n = ::write(signal_pipe[1], &byte, 1);
    errno = saved;
}

using Clock = std::chrono::steady_clock;

int passed(Clock::time_point since) {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count());
}

constexpr std::array<int, 4> caught = {SIGWINCH, SIGHUP, SIGTERM, SIGINT};

}  // namespace

struct Terminal::Impl {
    termios before{};
    std::array<struct sigaction, caught.size()> old_actions{};
    InputDecoder decoder;
    Clock::time_point last = Clock::now();      // when bytes came
    bool closed = false;
    bool resized = false;

    // Takes what has come. timeout in milliseconds, -1: for ever. Returns false if nothing has.
    bool wait(int timeout) {
        // select() and not poll(): poll() of macOS does not work with terminals.
        fd_set set;
        FD_ZERO(&set);
        FD_SET(STDIN_FILENO, &set);
        FD_SET(signal_pipe[0], &set);
        timeval tv{timeout / 1000, static_cast<decltype(timeval::tv_usec)>(timeout % 1000 * 1000)};
        const int n = ::select(std::max(STDIN_FILENO, signal_pipe[0]) + 1, &set, nullptr, nullptr,
                               timeout < 0 ? nullptr : &tv);
        if (n < 0) {
            if (errno != EINTR) closed = true;
            return errno == EINTR;
        }
        if (n == 0) return false;
        if (FD_ISSET(signal_pipe[0], &set)) {
            unsigned char number = 0;
            while (::read(signal_pipe[0], &number, 1) == 1) {
                (number == SIGWINCH ? resized : closed) = true;
            }
        }
        if (FD_ISSET(STDIN_FILENO, &set)) {
            std::array<char, 65536> data;
            const ssize_t got = ::read(STDIN_FILENO, data.data(), data.size());
            if (got > 0) {
                last = Clock::now();
                decoder.feed({data.data(), static_cast<std::size_t>(got)});
            } else if (got == 0 || (errno != EINTR && errno != EAGAIN)) {
                closed = true;
            }
        }
        return true;
    }

    std::optional<Event> ready() {
        // Keys pressed before the window was closed are given first: they may be a part of a text.
        if (auto e = decoder.next()) return e;
        if (closed) return Event::of(Event::Type::closed);
        if (resized) {
            resized = false;
            return Event::of(Event::Type::resize);
        }
        return std::nullopt;
    }
};

Terminal::Terminal() : impl_(std::make_unique<Impl>()) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) throw TerminalError("a terminal is required");
    if (tcgetattr(STDIN_FILENO, &impl_->before) != 0) throw TerminalError("the terminal cannot be set up");
    if (::pipe(signal_pipe) != 0) throw TerminalError("the terminal cannot be set up");
    for (const int fd : signal_pipe) {
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    struct sigaction action{};
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (std::size_t i = 0; i < caught.size(); ++i) sigaction(caught[i], &action, &impl_->old_actions[i]);
    termios raw = impl_->before;
    raw.c_iflag &= ~static_cast<tcflag_t>(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    raw.c_cflag &= ~static_cast<tcflag_t>(CSIZE | PARENB);
    raw.c_cflag |= CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
    write(terminal_start);
    write(mouse_start);
}

Terminal::~Terminal() {
    write(terminal_end);
    tcsetattr(STDIN_FILENO, TCSADRAIN, &impl_->before);
    for (std::size_t i = 0; i < caught.size(); ++i) sigaction(caught[i], &impl_->old_actions[i], nullptr);
    for (int& fd : signal_pipe) {
        ::close(fd);
        fd = -1;
    }
}

void Terminal::use_mouse(bool on) { write(on ? mouse_start : mouse_end); }

std::pair<int, int> Terminal::size() const {
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) return {ws.ws_col, ws.ws_row};
    return {80, 24};
}

void Terminal::write(std::string_view text) {
    while (!text.empty()) {
        const ssize_t n = ::write(STDOUT_FILENO, text.data(), text.size());
        if (n > 0) {
            text.remove_prefix(static_cast<std::size_t>(n));
        } else if (n < 0 && errno == EAGAIN) {
            pollfd out{STDOUT_FILENO, POLLOUT, 0};
            ::poll(&out, 1, 100);
        } else if (n == 0 || errno != EINTR) {
            return;                 // the terminal is gone; read() will say so
        }
    }
}

std::optional<Event> Terminal::read(int timeout) {
    const auto start = Clock::now();
    while (true) {
        if (auto e = impl_->ready()) return e;
        const int patience = impl_->decoder.patience();
        const int quiet = passed(impl_->last), waited = passed(start);
        if (patience >= 0 && quiet >= patience) {
            impl_->decoder.idle(quiet);
            continue;
        }
        if (timeout >= 0 && waited >= timeout) return std::nullopt;
        int pause = patience >= 0 ? patience - quiet : -1;
        if (timeout >= 0 && (pause < 0 || timeout - waited < pause)) pause = timeout - waited;
        impl_->wait(pause);
    }
}

bool Terminal::waiting() {
    if (!impl_->decoder.waiting()) impl_->wait(0);
    return impl_->decoder.waiting() || impl_->closed || impl_->resized;
}

}  // namespace dorli
