#include "drafts.h"

#include <algorithm>
#include <ctime>

namespace dorli {

namespace {

std::string now_utc() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char out[32];
    return std::string(out, std::strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &tm));
}

}  // namespace

std::vector<SavedDraft> saved_drafts(const Path& folder) {
    std::vector<SavedDraft> out;
    for (const Path& name : list_files(folder)) {
        if (name.extension() != ".json") continue;
        std::optional<Json> data;
        try {
            data = parse_json(read_file(folder / name));
        } catch (const DiskError&) {
            continue;
        }
        if (!data || !data->is_object() || !data->contains("place")) continue;
        const auto text = data->find("text"), time = data->find("time");
        if (text == data->end() || !text->is_string()) continue;
        out.push_back({folder / name, (*data)["place"], text->get<std::string>(),
                       time != data->end() && time->is_string() ? time->get<std::string>() : std::string()});
    }
    return out;
}

void Draft::adopt(const SavedDraft& draft) {
    file_ = draft.file;
    text_ = draft.text;
    due_.reset();
}

void Draft::change(const std::string& text, Clock::time_point now) {
    if (text == text_) return;
    text_ = text;
    // Counted from the first change that is not written: typing without a pause does not put the writing off.
    if (!due_) due_ = now + delay;
}

int Draft::patience(Clock::time_point now) const {
    if (!due_) return -1;
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(*due_ - now).count();
    return static_cast<int>(std::max<long long>(0, left));
}

void Draft::tick(Clock::time_point now) {
    if (due_ && now >= *due_ && !flush()) due_ = now + delay;
}

bool Draft::flush() {
    if (!due_) return problem_.empty();
    try {
        if (file_.empty()) {
            std::string stamp = now_utc();
            std::erase(stamp, ':');
            std::error_code e;
            int n = 1;
            do {
                file_ = folder_ / (stamp + "-" + std::to_string(n++) + ".json");
            } while (std::filesystem::exists(file_, e));
        }
        write_atomic(disk_, file_, dump_json({{"format", 1}, {"place", place_}, {"time", now_utc()}, {"text", text_}}));
    } catch (const DiskError& e) {
        problem_ = e.what();
        return false;
    }
    due_.reset();
    problem_.clear();
    return true;
}

void Draft::discard() {
    due_.reset();
    if (file_.empty()) return;
    disk_.remove(file_);
    file_.clear();
    text_.clear();
}

}  // namespace dorli
