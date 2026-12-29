// SPDX-License-Identifier: MIT
#pragma once
// icons.hpp — the little pictures, drawn as shapes
//
// Classic clients ship PNGs for these. mayag draws everything as signed
// distance fields, so these are the same pictures built from its shapes:
// they stay sharp at any scale and need no image upload.
//
//   ulist_icon   a 13px
//                glossy ball with a dark rim, one colour per prefix
//   tree_icon    server, channel, dialog and utility, 16px
//   glyph icons  close, the pan arrows, the expander, error

#include "base.hpp"

#include <array>
#include <memory>

namespace nx::kit::ui {

/// The user-mode prefix a user list row shows an icon for.
enum class Prefix { none, voice, halfop, op, owner, founder, netop };

[[nodiscard]] constexpr Prefix prefix_of(char p) {
    switch (p) {
        case '+': return Prefix::voice;
        case '%': return Prefix::halfop;
        case '@': return Prefix::op;
        case '&': return Prefix::owner;     // one level above op (protected/admin)
        case '~': return Prefix::founder;   // two above
        case '!': return Prefix::netop;     // three above
        default:  return Prefix::none;
    }
}
[[nodiscard]] constexpr char prefix_char(Prefix p) {
    switch (p) {
        case Prefix::voice: return '+';  case Prefix::halfop: return '%';
        case Prefix::op: return '@';     case Prefix::owner: return '&';
        case Prefix::founder: return '~'; case Prefix::netop: return '!';
        case Prefix::none: break;
    }
    return ' ';
}
/// one colour per prefix
[[nodiscard]] constexpr Rgb prefix_color(Prefix p) {
    switch (p) {
        case Prefix::voice:   return hex(0x4589db);
        case Prefix::halfop:  return hex(0x28bdab);
        case Prefix::op:      return hex(0x57af34);
        case Prefix::owner:   return hex(0xc1ca44);
        case Prefix::founder: return hex(0xdb8c20);
        case Prefix::netop:   return hex(0xdd4737);
        case Prefix::none:    break;
    }
    return hex(0x888a85);
}

/// A 13px ball in a 14px cell, rim darker, lit from the top left.
[[nodiscard]] inline Node ulist_icon(Prefix p, float cell = 14.0f) {
    if (p == Prefix::none) return gap_box(cell, cell);
    const Rgb c = prefix_color(p);
    const float d = cell - 1.0f;
    return (z(box() | size(d, d) | pill
                  | linear_gradient(lighten(c, 0.14f), darken(c, 0.06f), {0.2f, 0.0f}, {0.8f, 1.0f})
                  | border(1.0f, darken(c, 0.28f)),
              box() | size(d * 0.36f, d * 0.22f) | pill | bg(colors::white.fade(0.45f))
                  | absolute(d * 0.22f, d * 0.16f))
            | size(cell, cell)).build();
}

enum class TreeIcon { server, channel, dialog, util };

/// 16px, in greys and Tango tones.
[[nodiscard]] inline Node tree_icon(TreeIcon k, bool dark = false) {
    const Rgb ink   = dark ? hex(0xbabdb6) : hex(0x606060);
    const Rgb paper = dark ? hex(0x3a3a3a) : hex(0xfdfdfd);
    const Rgb grey  = hex(0x888a85);
    switch (k) {
        case TreeIcon::server:   // a monitor on a stand
            return (z(box() | size(12, 10) | bg(paper) | border(1, ink) | radius(1) | absolute(2, 1),
                      box() | size(8, 5) | bg(hex(0x729fcf)) | absolute(4, 3),
                      box() | size(4, 2) | bg(ink) | absolute(6, 11),
                      box() | size(10, 2) | bg(ink) | radius(1) | absolute(3, 13))
                    | size(16, 16)).build();
        case TreeIcon::channel:  // two speech bubbles
            return (z(box() | size(12, 9) | bg(paper) | border(1, grey) | radius(1.5f) | absolute(3, 0),
                      box() | size(12, 9) | bg(paper) | border(1, grey) | radius(1.5f) | absolute(0, 4),
                      box() | size(3, 3) | bg(paper) | border(1, grey) | absolute(2, 12))
                    | size(16, 16)).build();
        case TreeIcon::dialog: { // two people (Tango purple and green)
            const Rgb a = hex(0x5c3566), b = hex(0x4e9a06);
            return (z(box() | size(6, 6) | pill | bg(lighten(a, 0.2f)) | border(1, a) | absolute(2, 1),
                      box() | size(9, 6) | radius(4, 4, 0, 0) | bg(lighten(a, 0.2f)) | border(1, a) | absolute(0, 7),
                      box() | size(6, 6) | pill | bg(lighten(b, 0.15f)) | border(1, darken(b, 0.1f)) | absolute(8, 4),
                      box() | size(9, 6) | radius(4, 4, 0, 0) | bg(lighten(b, 0.15f)) | border(1, darken(b, 0.1f)) | absolute(7, 10))
                    | size(16, 16)).build();
        }
        case TreeIcon::util:     // a spanner: a ring with a notch, and its handle
            return (z(box() | size(9, 9) | pill | border(2.0f, grey) | absolute(1, 1),
                      box() | size(3, 3) | bg(dark ? hex(0x2d2d2d) : colors::white) | absolute(1, 1),
                      box() | size(9, 3) | radius(1.5f) | bg(hex(0x204a87)) | absolute(6, 9),
                      box() | size(3, 3) | radius(1.5f) | bg(hex(0x204a87)) | absolute(12, 12))
                    | size(16, 16)).build();
    }
    return gap_box(16, 16);
}

/// a glyph centred in a square (the symbolic icons: pan-*, window-close ...)
[[nodiscard]] inline Node glyph_icon(std::string_view g, Rgb c, float box_px = 16.0f, float glyph = 12.0f) {
    return (h(text_owned(std::string{g}) | glyph_size(glyph) | fg(c)) | center | size(box_px, box_px)).build();
}
namespace detail {
/// Up to four strokes or one filled shape in a square, its points in 0..1 of it.
struct Mark {
    std::array<Vec2, 5> at{};
    int   n = 0;              ///< points: a polyline, or (`pairs`) separate strokes, or (`fill`) a quad
    bool  pairs = false, fill = false;
    Rgb   c{};
    float stroke = 1.6f, box = 14;
};
[[nodiscard]] inline Node mark(Mark m) {
    const auto draw = [](DrawList& dl, const Rect& r, const void* p) {
        const Mark& d = *static_cast<const Mark*>(p);
        const float k = r.width() / d.box;            // logical -> painted pixels
        const auto at = [&](int i) {
            const Vec2 v = d.at[static_cast<std::size_t>(i)];
            return Vec2{r.origin.x + v.x * r.width(), r.origin.y + v.y * r.height()};
        };
        if (d.fill) { dl.quad(at(0), at(1), at(2), at(3), d.c); return; }
        for (int i = 0; i + 1 < d.n; i += d.pairs ? 2 : 1) dl.line(at(i), at(i + 1), d.stroke * k, d.c);
    };
    Style s;
    s.layout.width = s.layout.min_width = px(m.box);
    s.layout.height = s.layout.min_height = px(m.box);
    return Node::make_canvas(draw, std::make_shared<const Mark>(m), std::move(s));
}
}  // namespace detail

/// A check mark: two strokes, the same in every font and at every scale.
[[nodiscard]] inline Node tick(Rgb c, float box_px = 12, float stroke = 1.9f) {
    return detail::mark({.at = {Vec2{0.17f, 0.54f}, Vec2{0.40f, 0.77f}, Vec2{0.84f, 0.26f}}, .n = 3, .c = c, .stroke = stroke, .box = box_px});
}
/// A cross: close, remove.
[[nodiscard]] inline Node cross(Rgb c, float box_px = 16, float stroke = 1.5f) {
    return detail::mark({.at = {Vec2{0.29f, 0.29f}, Vec2{0.71f, 0.71f}, Vec2{0.71f, 0.29f}, Vec2{0.29f, 0.71f}}, .n = 4, .pairs = true,
                         .c = c, .stroke = stroke, .box = box_px});
}
/// GTK2's solid triangle, `span` of the box wide.
[[nodiscard]] inline Node triangle(char dir, Rgb c, float box_px = 14, float span = 0.56f) {
    const float a = span / 2, b = span * 0.29f, t = 0.02f;   // half the base, half the height, half the (blunt) tip
    std::array<Vec2, 5> p{};
    switch (dir) {
        case 'u': p = {Vec2{0.5f - a, 0.5f + b}, Vec2{0.5f - t, 0.5f - b}, Vec2{0.5f + t, 0.5f - b}, Vec2{0.5f + a, 0.5f + b}}; break;
        case 'l': p = {Vec2{0.5f + b, 0.5f - a}, Vec2{0.5f - b, 0.5f - t}, Vec2{0.5f - b, 0.5f + t}, Vec2{0.5f + b, 0.5f + a}}; break;
        case 'r': p = {Vec2{0.5f - b, 0.5f - a}, Vec2{0.5f + b, 0.5f - t}, Vec2{0.5f + b, 0.5f + t}, Vec2{0.5f - b, 0.5f + a}}; break;
        default:  p = {Vec2{0.5f - a, 0.5f - b}, Vec2{0.5f - t, 0.5f + b}, Vec2{0.5f + t, 0.5f + b}, Vec2{0.5f + a, 0.5f - b}}; break;
    }
    return detail::mark({.at = p, .n = 4, .fill = true, .c = c, .box = box_px});
}
[[nodiscard]] inline Node close_icon(Rgb c, float px = 16.0f) { return cross(c, px); }
/// A chevron (⌄ ⌃ ‹ ›): two capsule strokes meeting at the tip, crisp
/// at any size and in any font.
[[nodiscard]] inline Node chevron(char dir, Rgb c, float box_px = 14, float stroke = 1.6f) {
    struct Data { char dir; Rgb c; float stroke; float box; };
    const auto draw = [](DrawList& dl, const Rect& r, const void* p) {
        const Data& d = *static_cast<const Data*>(p);
        const float k = r.width() / d.box;            // logical -> painted pixels
        const Vec2 m = r.center();
        const float a = d.box * 0.2f * k, b = d.box * 0.11f * k;   // half the span, the depth
        Vec2 p0, tip, p1;
        switch (d.dir) {
            case 'u': p0 = {m.x - a, m.y + b}; tip = {m.x, m.y - b}; p1 = {m.x + a, m.y + b}; break;
            case 'l': p0 = {m.x + b, m.y - a}; tip = {m.x - b, m.y}; p1 = {m.x + b, m.y + a}; break;
            case 'r': p0 = {m.x - b, m.y - a}; tip = {m.x + b, m.y}; p1 = {m.x - b, m.y + a}; break;
            default:  p0 = {m.x - a, m.y - b}; tip = {m.x, m.y + b}; p1 = {m.x + a, m.y - b}; break;
        }
        dl.line(p0, tip, d.stroke * k, d.c);
        dl.line(tip, p1, d.stroke * k, d.c);
    };
    Style s;
    s.layout.width = px(box_px);
    s.layout.height = px(box_px);
    s.layout.min_width = px(box_px);
    s.layout.min_height = px(box_px);
    return Node::make_canvas(draw, std::make_shared<const Data>(Data{dir, c, stroke, box_px}), std::move(s));
}
[[nodiscard]] inline Node arrow_icon(char dir, Rgb c, float px = 16.0f) { return chevron(dir, c, px); }
/// dialog-error: the red disc with "!" an entry shows when it's wrong
[[nodiscard]] inline Node error_icon(float px = 16.0f) {
    return (h(text<"!"> | glyph_size(px * 0.7f) | bold | fg(colors::white))
            | center | size(px, px) | pill | bg(hex(0xcc0000))).build();
}

}  // namespace nx::kit::ui
