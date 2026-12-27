// Asking the internet, only when the user has asked for it. Nothing but https is used, and nothing is sent about the
// user or the computer.
#pragma once

#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "json.h"

namespace dorli {

// The text is shown to the user.
class NetError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
// The site has no such page.
class NotFound : public NetError {
public:
    NotFound();
};
// The user does not want to wait any longer.
struct Stopped {};

class Net {
public:
    using Parameters = std::vector<std::pair<std::string, std::string>>;
    // Told while a file arrives: bytes so far, and all of them, 0 if the site does not say.
    using Progress = std::function<void(std::uint64_t done, std::uint64_t total)>;
    static constexpr std::size_t max_answer = 8 << 20;

    Net() = default;
    virtual ~Net() = default;
    Net(const Net&) = delete;
    Net& operator=(const Net&) = delete;

    // Threads may call it at the same time. Throws NetError, and Stopped soon after stop becomes true. progress is for a
    // file, which has to arrive as it is, whatever the site says about its compression.
    virtual std::string get(const std::string& url, const std::atomic<bool>& stop, std::size_t max = max_answer,
                            const Progress& progress = {}) const = 0;
    Json json(const std::string& url, const Parameters& parameters, const std::atomic<bool>& stop) const;
};

// The real one. only_https is for the tests, which have a site of their own.
class Web final : public Net {
public:
    explicit Web(bool only_https = true) : only_https_(only_https) {}
    std::string get(const std::string& url, const std::atomic<bool>& stop, std::size_t max = max_answer,
                    const Progress& progress = {}) const override;

private:
    bool only_https_;
};

// "https://a/b" and {{"q", "война и мир"}} -> "https://a/b?q=%D0%B2..."
std::string with_parameters(std::string url, const Net::Parameters& parameters);

// Work in a thread of its own. The destructor asks it to stop and waits.
class Task {
public:
    explicit Task(std::function<void(const std::atomic<bool>& stop)> work);
    ~Task();
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    bool done() const { return done_; }
    void stop() { stop_ = true; }
    // Only when it is done: throws what the work has thrown.
    void result();

private:
    std::atomic<bool> stop_ = false, done_ = false;
    std::exception_ptr error_;
    std::thread thread_;            // the last one: it uses the others
};

}  // namespace dorli
