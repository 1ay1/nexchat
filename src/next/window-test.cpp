// SPDX-License-Identifier: MIT
// The window's own self test and pictures (../fe-mayag/app/testing.hpp).
#include "../fe-mayag/app/bench.hpp"
#include "../fe-mayag/app/testing.hpp"

#include "window.hpp"

namespace nx::next {
int self_test(mayag::AppConfig cfg) {
    if (std::string_view{std::getenv("NEXCHAT_SELFTEST")} == "bench") return gui::bench_program<Window>(std::move(cfg));
    return gui::test_program<Window>(std::move(cfg));
}
int shot(const char* png, mayag::AppConfig cfg) { return gui::shot_program<Window>(png, std::move(cfg)); }
}  // namespace nx::next
