// SPDX-License-Identifier: MIT
#pragma once
// tray_icons.hpp: nexchat's icon as the tray shows it: plain, with HexChat's
// envelope on it for messages, or its ! when one is for you (red here: HexChat's
// is blue, and so is our icon)

#include "logo.hpp"

#include <string>
#include <string_view>

namespace nx::kit::ui {

/// Drawn over the logo, in its 64 x 64.
inline constexpr std::string_view tray_envelope = R"svg(
  <path style="fill:#ff80e8;stroke:#ffffff;stroke-width:3;stroke-linejoin:round" d="M 11,17 H 53 V 47 H 11 Z" />
  <path style="fill:none;stroke:#ffffff;stroke-width:3;stroke-linejoin:round" d="M 12,18 L 32,33 L 52,18" />
)svg";
inline constexpr std::string_view tray_exclamation = R"svg(
  <path style="fill:#e5322d;stroke:#ffffff;stroke-width:3" d="M 32,5 C 39,5 43,8.5 42,14 L 37,38 C 36,42 28,42 27,38 L 22,14 C 21,8.5 25,5 32,5 Z" />
  <path style="fill:#e5322d;stroke:#ffffff;stroke-width:3" d="M 38,52 C 38,55.3 35.3,58 32,58 C 28.7,58 26,55.3 26,52 C 26,48.7 28.7,46 32,46 C 35.3,46 38,48.7 38,52 Z" />
)svg";

[[nodiscard]] inline imageio::DecodedImage tray_icon(std::string_view mark, int px) {
    std::string svg{logo_svg};
    svg.insert(svg.rfind("</svg>"), mark);
    return imageio::render_svg(svg, px, px);
}

}  // namespace nx::kit::ui
