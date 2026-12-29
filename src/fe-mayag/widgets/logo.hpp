// SPDX-License-Identifier: MIT
#pragma once
// logo.hpp — the nexchat logo (data/icons/nexchat.svg) as a texture
//
//   init:  Cmd{logo_upload()}         once, from the program's init
//   view:  logo(56)                    any window: images are shared
//
// The SVG is drawn once, big enough for the largest place it shows at 2x,
// and the GPU scales it down from there.

#include "logo_svg.hpp"

#include <mayag/mayag.hpp>
#include <mayag/image/svg.hpp>

namespace nx::kit::ui {

using namespace mayag;
using namespace mayag::dsl;

/// The texture slot the logo lives in.
inline constexpr std::uint32_t logo_texture = 0x1cc0;

/// The logo rasterised, `px` pixels square.
[[nodiscard]] inline ImageData logo_pixels(int px = 192) {
    imageio::DecodedImage d = imageio::render_svg(logo_svg, px, px);
    ImageData out;
    out.width = d.width;
    out.height = d.height;
    out.rgba = std::move(d.rgba);
    return out;
}

/// The effect that puts the logo on the GPU (every window shares it).
[[nodiscard]] inline UploadImage logo_upload() { return upload(logo_texture, logo_pixels()); }

/// The logo, `side` logical pixels square.
[[nodiscard]] inline Node logo(float side) { return (image(logo_texture) | size(side, side)).build(); }

}  // namespace nx::kit::ui
