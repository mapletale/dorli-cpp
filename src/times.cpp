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

}  // namespace dorli
