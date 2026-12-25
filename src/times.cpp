#include "times.h"

#include <ctime>

namespace dorli {

std::string utc_now() {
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

std::string local_time(std::int64_t nanoseconds) {
    const auto t = static_cast<std::time_t>(nanoseconds / 1'000'000'000);
    std::tm tm{};
#ifdef _WIN32
    if (localtime_s(&tm, &t) != 0) return "";
#else
    if (!localtime_r(&t, &tm)) return "";
#endif
    char out[32];
    return std::string(out, std::strftime(out, sizeof out, "%d.%m.%Y %H:%M", &tm));
}

}  // namespace dorli
