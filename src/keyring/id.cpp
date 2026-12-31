// SPDX-License-Identifier: MIT
#include "keyring.hpp"

#include <random>

namespace nx::keyring {

std::string new_id() {
    static constexpr char digits[] = "0123456789abcdef";
    std::random_device random;
    std::string out;
    for (int i = 0; i < 4; ++i)
        for (auto [n, k] = std::pair{random(), 0}; k < 8; ++k, n >>= 4) out += digits[n & 15];
    return out;
}

}  // namespace nx::keyring
