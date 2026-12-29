// SPDX-License-Identifier: MIT
#pragma once
// local_time.hpp: a time as the clock on the wall has it. Windows has its own
// localtime_r, with the arguments the other way round.

#include <ctime>

namespace nx {

[[nodiscard]] inline std::tm local_time(std::time_t t) {
    std::tm tm{};
#ifdef _WIN32
    (void)localtime_s(&tm, &t);
#else
    (void)localtime_r(&t, &tm);
#endif
    return tm;
}

}  // namespace nx
