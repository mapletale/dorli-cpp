// Texts that are being typed, kept on the disk until they are saved in their place. After a sudden end of the
// program they are offered back.
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "disk.h"
#include "json.h"

namespace dorli {

struct SavedDraft {
    Path file;
    Json place;             // where the text belongs, as it was given to Draft
    std::string text;
    std::string time;       // UTC, 2026-12-25T14:00:00Z
};

// All the drafts of a folder. A file that is no draft is left alone.
std::vector<SavedDraft> saved_drafts(const Path& folder);

class Draft {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds delay{1000};     // no more than this much typing can be lost

    // Nothing is written until the text changes. Earlier drafts of the same place stay beside this one.
    Draft(Disk& disk, Path folder, Json place) : disk_(disk), folder_(std::move(folder)), place_(std::move(place)) {}

    // Goes on with a draft that the user has taken back.
    void adopt(const SavedDraft& draft);

    void change(const std::string& text, Clock::time_point now = Clock::now());
    // Writes the draft if it is time to.
    void tick(Clock::time_point now = Clock::now());
    // Milliseconds until tick() has something to do; -1: never.
    int patience(Clock::time_point now = Clock::now()) const;
    // Writes the draft at once. Returns false if the disk does not take it; the next tick() tries again.
    bool flush();
    // The text is saved in its place, or the user does not want it.
    void discard();
    // Why the last writing failed, or an empty text.
    const std::string& problem() const { return problem_; }

private:
    Disk& disk_;
    Path folder_;
    Json place_;
    Path file_;
    std::string text_;
    std::optional<Clock::time_point> due_;
    std::string problem_;
};

}  // namespace dorli
