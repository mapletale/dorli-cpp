#pragma once

#include <cstdint>
#include <string>

namespace dorli {

// The time now, UTC, the way it is kept in the cards: "2026-12-25T14:00:00Z".
std::string utc_now();
// The local time of nanoseconds since 1970: "25.12.2026 14:00"
std::string local_time(std::int64_t nanoseconds);

}  // namespace dorli
