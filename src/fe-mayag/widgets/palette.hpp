// SPDX-License-Identifier: MIT
#pragma once
// palette.hpp — the 42-colour palette of the classic IRC look
//
//   0-15   mIRC colours (what ^C codes pick)
//   16-31  the client's own copies: text events and nick colours use these
//   32 mark fg, 33 mark bg (selection), 34 fg, 35 bg (the chat box),
//   36 marker line, 37 new data, 38 highlight, 39 new msg (tab states),
//   40 away user, 41 spell checker underline
//
// The light set is the classic default (16-bit colors.conf values); the
// dark set uses Tango's light tones so every colour reads on a dark box.

#include <mayag/mayag.hpp>

#include <kit/core/text_events.hpp>

#include <array>
#include <cstdint>
#include <string_view>

namespace nx::kit::ui {

using Rgb = mayag::Color<mayag::Srgb>;

enum Col : int {
    COL_MARK_FG = 32, COL_MARK_BG = 33, COL_FG = 34, COL_BG = 35, COL_MARKER = 36,
    COL_NEW_DATA = 37, COL_HILIGHT = 38, COL_NEW_MSG = 39, COL_AWAY = 40, COL_SPELL = 41,
    MAX_COL = 41,
};

[[nodiscard]] constexpr Rgb hex(std::uint32_t rgb) {
    return Rgb{static_cast<float>((rgb >> 16) & 0xff) / 255.0f,
               static_cast<float>((rgb >> 8) & 0xff) / 255.0f,
               static_cast<float>(rgb & 0xff) / 255.0f, 1.0f};
}
/// a 16-bit colors.conf triple
[[nodiscard]] constexpr Rgb c16(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
    return Rgb{static_cast<float>(r) / 65535.0f, static_cast<float>(g) / 65535.0f,
               static_cast<float>(b) / 65535.0f, 1.0f};
}

struct Palette {
    std::array<Rgb, MAX_COL + 1> c{};
    friend bool operator==(const Palette&, const Palette&) = default;

    [[nodiscard]] constexpr Rgb operator[](int i) const { return c[static_cast<std::size_t>(i)]; }
    [[nodiscard]] constexpr Rgb fg() const { return c[COL_FG]; }
    [[nodiscard]] constexpr Rgb bg() const { return c[COL_BG]; }
    [[nodiscard]] constexpr Rgb mark_fg() const { return c[COL_MARK_FG]; }
    [[nodiscard]] constexpr Rgb mark_bg() const { return c[COL_MARK_BG]; }

    /// the classic light defaults
    [[nodiscard]] static constexpr Palette light() {
        Palette p;
        constexpr std::array<Rgb, 16> mirc{
            c16(0xd3d3, 0xd7d7, 0xcfcf), c16(0x2e2e, 0x3434, 0x3636), c16(0x3434, 0x6565, 0xa4a4),
            c16(0x4e4e, 0x9a9a, 0x0606), c16(0xcccc, 0x0000, 0x0000), c16(0x8f8f, 0x3939, 0x0202),
            c16(0x5c5c, 0x3535, 0x6666), c16(0xcece, 0x5c5c, 0x0000), c16(0xc4c4, 0xa0a0, 0x0000),
            c16(0x7373, 0xd2d2, 0x1616), c16(0x1111, 0xa8a8, 0x7979), c16(0x5858, 0xa1a1, 0x9d9d),
            c16(0x5757, 0x7979, 0x9e9e), c16(0xa0d0, 0x42d4, 0x6562), c16(0x5555, 0x5757, 0x5353),
            c16(0x8888, 0x8a8a, 0x8585)};
        for (std::size_t i = 0; i < 16; ++i) { p.c[i] = mirc[i]; p.c[i + 16] = mirc[i]; }
        p.c[COL_MARK_FG]  = c16(0xd3d3, 0xd7d7, 0xcfcf);
        p.c[COL_MARK_BG]  = c16(0x2020, 0x4a4a, 0x8787);
        p.c[COL_FG]       = c16(0x2512, 0x29e8, 0x2b85);
        p.c[COL_BG]       = c16(0xfae0, 0xfae0, 0xf8c4);
        p.c[COL_MARKER]   = c16(0x8f8f, 0x3939, 0x0202);
        p.c[COL_NEW_DATA] = c16(0x3434, 0x6565, 0xa4a4);
        p.c[COL_HILIGHT]  = c16(0x4e4e, 0x9a9a, 0x0606);
        p.c[COL_NEW_MSG]  = c16(0xcece, 0x5c5c, 0x0000);
        p.c[COL_AWAY]     = c16(0x8888, 0x8a8a, 0x8585);
        p.c[COL_SPELL]    = c16(0xa4a4, 0x0000, 0x0000);
        return p;
    }

    /// the dark-mode defaults: Tango's light tones
    [[nodiscard]] static constexpr Palette dark() {
        Palette p;
        constexpr std::array<std::uint32_t, 16> mirc{
            0xeeeeec, 0x2e3436, 0x729fcf, 0x73d216, 0xef2929, 0xc17d11, 0xad7fa8, 0xfcaf3e,
            0xfce94f, 0x8ae234, 0x2ec4a0, 0x34e2e2, 0x9db8d2, 0xe07bb0, 0x888a85, 0xbabdb6};
        for (std::size_t i = 0; i < 16; ++i) { p.c[i] = hex(mirc[i]); p.c[i + 16] = hex(mirc[i]); }
        p.c[COL_MARK_FG]  = hex(0xffffff);
        p.c[COL_MARK_BG]  = hex(0x2a5d9a);
        p.c[COL_FG]       = hex(0xe4e4e2);
        p.c[COL_BG]       = hex(0x1e1e1e);
        p.c[COL_MARKER]   = hex(0xcc6633);
        p.c[COL_NEW_DATA] = hex(0x729fcf);
        p.c[COL_HILIGHT]  = hex(0x8ae234);
        p.c[COL_NEW_MSG]  = hex(0xfcaf3e);
        p.c[COL_AWAY]     = hex(0x888a85);
        p.c[COL_SPELL]    = hex(0xef2929);
        return p;
    }
};

/// The palette slot a nick is drawn in (the chat's and the user list's agree).
[[nodiscard]] constexpr int nick_color_index(std::string_view nick) { return core::nick_color(nick); }

}  // namespace nx::kit::ui
