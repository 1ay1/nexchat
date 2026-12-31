// SPDX-License-Identifier: MIT
#pragma once
// scene.hpp: the pictures some themes have behind their glass panes
//
// A scene is drawn, not loaded: a few hundred shapes in the theme's own inks,
// sharp at any size and still (it costs nothing while nothing happens). Its
// numbers are in its own pixels: about a window's on a window, fewer on the
// small picture of a theme in Preferences. What it does to the text on top is
// known (Fx::behind), and make_legible() counts it in.

#include "look.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace nx::kit::ui {

namespace scenes {

struct Art {
    Scene scene = Scene::none;
    Rgb   a, b, ground;      ///< the two inks, and what's behind them
    float alpha = 0.5f;
};

/// The same "random" number for the same place, every frame.
[[nodiscard]] inline float rnd(int i, int salt = 0) {
    std::uint32_t h = static_cast<std::uint32_t>(i) * 0x9e3779b1u ^ static_cast<std::uint32_t>(salt) * 0x85ebca77u;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return static_cast<float>(h & 0xffffffu) / 16777216.0f;
}

struct Brush {
    DrawList& dl;
    Vec2  o;
    float k, w, h;           ///< painted pixels in one of ours; the size, in ours
    const Art& art;

    [[nodiscard]] Vec2 at(float x, float y) const { return {o.x + x * k, o.y + y * k}; }
    /// see-through ink, for what's in the air
    [[nodiscard]] Rgb ink(Rgb c, float t = 1) const { return c.fade(art.alpha * t); }
    /// the same against the ground, for solid shapes that overlap
    [[nodiscard]] Rgb solid(Rgb c, float t = 1) const { return mix(art.ground, c, art.alpha * t); }
    void rect(float x, float y, float rw, float rh, Rgb c, float round = 0) const {
        dl.fill_rect(Rect{at(x, y), Vec2{rw * k, rh * k}}, c, Corners{round * k});
    }
    void dot(float x, float y, float r, Rgb c) const { dl.circle(at(x, y), r * k, c); }
    void ring(float x, float y, float r, float t, Rgb c) const { dl.ring(at(x, y), r * k, t * k, c); }
    void line(float x0, float y0, float x1, float y1, float t, Rgb c) const { dl.line(at(x0, y0), at(x1, y1), t * k, c); }
    void quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Rgb col) const { dl.quad(at(a.x, a.y), at(b.x, b.y), at(c.x, c.y), at(d.x, d.y), col); }
    /// a box turned by `turn` radians
    void turned(float x, float y, float rw, float rh, float turn, Rgb c) const {
        const float s = std::sin(turn), q = std::cos(turn);
        const auto p = [&](float dx, float dy) { return Vec2{x + dx * q - dy * s, y + dx * s + dy * q}; };
        quad(p(-rw / 2, -rh / 2), p(rw / 2, -rh / 2), p(rw / 2, rh / 2), p(-rw / 2, rh / 2), c);
    }
    [[nodiscard]] int per(float area, int most) const { return std::min(most, static_cast<int>(w * h / area)); }
};

inline void stars(const Brush& p, float down = 1) {
    for (int i = 0, n = p.per(5200, 260); i < n; ++i) {
        const float x = rnd(i, 1) * p.w, y = rnd(i, 2) * p.h * down, big = rnd(i, 3);
        p.dot(x, y, 0.6f + big * big * 1.3f, p.ink(big > 0.8f ? p.art.b : p.art.a, 0.45f + 0.75f * rnd(i, 4)));
        if (big > 0.965f) {
            p.line(x - 6, y, x + 6, y, 0.8f, p.ink(p.art.a, 0.7f));
            p.line(x, y - 6, x, y + 6, 0.8f, p.ink(p.art.a, 0.7f));
        }
    }
}

/// A sun in slices over a grid that runs to the horizon.
inline void sunset(const Brush& p) {
    stars(p, 0.5f);
    const float sky = p.h * 0.62f, r = std::min(p.w * 0.2f, p.h * 0.36f), cx = p.w * 0.6f, cy = sky - r * 0.35f;
    for (float y = -r; y < r * 0.35f; y += 2) {
        const float t = (y + r) / (r * 1.35f), slice = std::fmod(y + r, r * 0.17f) / (r * 0.17f);
        if (y > -r * 0.35f && slice < 0.12f + t * 0.42f) continue;      // the gaps widen on the way down
        const float half = std::sqrt(std::max(r * r - y * y, 0.0f));
        p.rect(cx - half, cy + y, half * 2, 2.05f, p.solid(mix(p.art.b, p.art.a, t), 1.15f));
    }
    p.line(0, sky, p.w, sky, 1.6f, p.ink(p.art.a, 1.4f));
    for (int i = 1; i < 12; ++i) {
        const float t = static_cast<float>(i) / 11, y = sky + (p.h - sky) * t * t;
        p.line(0, y, p.w, y, 1.0f + t * 0.8f, p.ink(p.art.a, 0.35f + 0.55f * t));
    }
    for (int i = -16; i <= 16; ++i) p.line(cx + static_cast<float>(i) * p.w * 0.018f, sky, cx + static_cast<float>(i) * p.w * 0.13f, p.h, 1.2f, p.ink(p.art.a, 0.7f));
}

/// Columns of falling signs, brightest at their foot.
inline void rain(const Brush& p) {
    constexpr float cell = 2.6f, step = 13, col = 21;
    std::vector<DrawList::RectFill> all;
    for (int c = 0; static_cast<float>(c) * col < p.w; ++c) {
        const int len = 7 + static_cast<int>(rnd(c, 1) * 13);
        const float foot = rnd(c, 2) * (p.h + 80);
        for (int i = 0; i < len; ++i) {
            const float y = foot - static_cast<float>(i) * step;
            if (y < -step || y > p.h) continue;
            const float t = 1.0f - static_cast<float>(i) / static_cast<float>(len);
            const Rgb ink = p.ink(i == 0 ? p.art.b : p.art.a, i == 0 ? 1.5f : 0.15f + t * 0.9f);
            for (int bit = 0; bit < 9; ++bit)
                if (rnd(c * 977 + i * 31 + bit, 5) > 0.5f)
                    all.push_back({Rect{{(static_cast<float>(c) * col + 5 + static_cast<float>(bit % 3) * cell) * p.k, (y + static_cast<float>(bit / 3) * cell) * p.k}, Vec2{cell * 0.85f * p.k}}, ink});
        }
    }
    p.dl.fill_rects(all, p.o);
}

/// The lines of a picture tube, and the bright band that rolls down it.
inline void scanlines(const Brush& p) {
    for (float y = 0; y < p.h; y += 3) p.rect(0, y, p.w, 1, p.ink(p.art.a, 0.3f));
    for (int i = 0; i < 24; ++i) p.rect(0, p.h * 0.3f + static_cast<float>(i) * 4, p.w, 4, p.ink(p.art.b, 0.16f * std::sin(static_cast<float>(i) / 23 * 3.14f)));
}

inline void petals(const Brush& p) {
    for (int i = 0, n = p.per(9000, 120); i < n; ++i) {
        const float x = rnd(i, 1) * p.w, y = rnd(i, 2) * p.h, s = 3 + rnd(i, 3) * 5, turn = rnd(i, 4) * 6.28f;
        const float c = std::cos(turn), q = std::sin(turn);
        const Rgb ink = p.solid(i % 3 ? p.art.a : p.art.b, 0.45f + rnd(i, 5) * 0.55f);
        // round at one end, narrow at the other, a little bent
        for (int d = 0; d < 6; ++d) {
            const float t = static_cast<float>(d) / 5, along = t * s * 1.9f, bend = t * t * s * 0.5f;
            p.dot(x + c * along - q * bend, y + q * along + c * bend, s * (0.95f - 0.72f * t), ink);
        }
    }
}

inline void snow(const Brush& p) {
    p.dot(p.w * 0.25f, p.h * 0.9f + p.w * 0.8f, p.w * 0.8f, p.solid(p.art.b, 0.5f));
    p.dot(p.w * 0.85f, p.h * 0.84f + p.w * 0.7f, p.w * 0.7f, p.solid(p.art.b, 0.75f));
    for (int i = 0, n = p.per(4600, 280); i < n; ++i) p.dot(rnd(i, 1) * p.w, rnd(i, 2) * p.h, 0.9f + rnd(i, 3) * 2.4f, p.ink(p.art.a, 0.35f + 0.8f * rnd(i, 4)));
}

inline void bubbles(const Brush& p) {
    for (int i = 0, n = p.per(13000, 90); i < n; ++i) {
        const float r = 3 + rnd(i, 3) * rnd(i, 4) * 34, x = rnd(i, 1) * p.w, y = rnd(i, 2) * p.h;
        const Rgb c = i % 4 ? p.art.a : p.art.b;
        p.dot(x, y, r, p.ink(c, 0.16f));
        p.ring(x, y, r, 1.2f, p.ink(c, 0.8f));
        p.dot(x - r * 0.35f, y - r * 0.38f, r * 0.16f, p.ink(c, 1.1f));
    }
}

/// Two rows of towers with their lights on.
inline void skyline(const Brush& p) {
    stars(p, 0.55f);
    p.dot(p.w * 0.78f, p.h * 0.2f, 34, p.solid(p.art.b, 0.9f));
    for (int row = 0; row < 2; ++row) {
        float x = row ? -20.0f : -6.0f;
        for (int i = 0; x < p.w; ++i) {
            const int id = i + row * 400;
            const float bw = 34 + rnd(id, 1) * 46, top = p.h * (row ? 0.42f : 0.62f) * (0.35f + 0.65f * rnd(id, 2));
            const float y = p.h - top;
            if (row == 0) {
                p.rect(x, y, bw, top, p.solid(p.art.a, 0.32f));
                if (rnd(id, 3) > 0.7f) p.line(x + bw / 2, y, x + bw / 2, y - 26, 1.4f, p.solid(p.art.a, 0.5f));
            } else {
                p.rect(x, y, bw, top, p.solid(p.art.a, 0.14f));
                p.rect(x, y, bw, 1.4f, p.ink(p.art.a, 0.8f));
                for (float wy = y + 9; wy < p.h - 4; wy += 11)
                    for (float wx = x + 7; wx < x + bw - 7; wx += 9)
                        if (const float on = rnd(static_cast<int>(wx * 13 + wy * 7), id); on > 0.62f) p.rect(wx, wy, 4, 5, p.ink(on > 0.9f ? p.art.a : p.art.b, 0.9f));
            }
            x += bw + (row ? 5.0f : 1.0f);
        }
    }
}

inline void blueprint(const Brush& p) {
    int i = 0;
    for (float x = 0; x < p.w; x += 20, ++i) p.rect(x, 0, 1, p.h, p.ink(p.art.a, i % 5 ? 0.22f : 0.6f));
    i = 0;
    for (float y = 0; y < p.h; y += 20, ++i) p.rect(0, y, p.w, 1, p.ink(p.art.a, i % 5 ? 0.22f : 0.6f));
    const float cx = p.w * 0.66f, cy = p.h * 0.52f, r = std::min(p.w, p.h) * 0.27f;
    for (const float t : {1.0f, 0.72f, 0.24f}) p.ring(cx, cy, r * t, 1.4f, p.ink(p.art.b, 1.0f));
    for (int a = 0; a < 24; ++a) {
        const float t = static_cast<float>(a) * 0.2618f, c = std::cos(t), s = std::sin(t);
        p.line(cx + c * r, cy + s * r, cx + c * r * (a % 6 ? 1.06f : 1.2f), cy + s * r * (a % 6 ? 1.06f : 1.2f), 1.4f, p.ink(p.art.b, 1.0f));
    }
    p.line(cx - r * 1.35f, cy, cx + r * 1.35f, cy, 1, p.ink(p.art.b, 0.7f));
    p.line(cx, cy - r * 1.35f, cx, cy + r * 1.35f, 1, p.ink(p.art.b, 0.7f));
}

/// Traces that turn at 45 degrees, from pad to pad.
inline void circuit(const Brush& p) {
    for (int i = 0, n = p.per(15000, 80); i < n; ++i) {
        float x = std::floor(rnd(i, 1) * p.w / 16) * 16, y = std::floor(rnd(i, 2) * p.h / 16) * 16;
        const Rgb c = p.ink(i % 5 ? p.art.a : p.art.b, 0.8f);
        p.ring(x, y, 3.6f, 1.5f, c);
        int dir = static_cast<int>(rnd(i, 3) * 8);
        for (int leg = 0; leg < 3; ++leg) {
            const float t = static_cast<float>(dir) * 0.7854f, len = (2 + std::floor(rnd(i, 10 + leg) * 5)) * 16;
            const float sx = std::cos(t), sy = std::sin(t), from = leg ? 0.0f : 4.0f;
            const float nx = x + sx * len, ny = y + sy * len;
            p.line(x + sx * from, y + sy * from, nx, ny, 1.6f, c);
            x = nx, y = ny;
            dir = (dir + (rnd(i, 20 + leg) > 0.5f ? 1 : 7)) % 8;
        }
        p.dot(x, y, 3.2f, c);
    }
}

inline void waves(const Brush& p) {
    for (int row = 0; row < 5; ++row) {
        const float t = static_cast<float>(row) / 4, base = p.h * (0.46f + 0.12f * static_cast<float>(row)), len = 150 + 50 * rnd(row, 1);
        const Rgb c = p.solid(mix(p.art.a, p.art.b, t), 0.3f + 0.55f * t);
        const auto y = [&](float x) { return base + std::sin(x / len + rnd(row, 2) * 6.28f) * 15 + std::sin(x / len * 2.3f + rnd(row, 3) * 6) * 6; };
        for (float x = 0; x < p.w; x += 14) p.quad({x, y(x)}, {x + 15, y(x + 15)}, {x + 15, p.h + 2}, {x, p.h + 2}, c);
    }
}

inline void mountains(const Brush& p) {
    p.dot(p.w * 0.7f, p.h * 0.3f, std::min(p.w, p.h) * 0.1f, p.solid(p.art.b, 0.8f));
    for (int row = 0; row < 3; ++row) {
        const float t = static_cast<float>(row) / 2, foot = p.h * (0.78f + 0.13f * t);
        const Rgb c = p.solid(p.art.a, 0.4f + 0.5f * t);
        for (int i = 0; static_cast<float>(i) * 120 < p.w + 240; ++i) {
            const float x = (static_cast<float>(i) - 0.5f) * 120 + rnd(i, row) * 70, up = p.h * (0.44f - 0.12f * t) * (0.45f + 0.55f * rnd(i, row + 9)), half = 110 + up * 0.55f;
            p.quad({x, foot - up}, {x + half, foot}, {x, foot + 1}, {x - half, foot}, c);
            if (row == 0 && up > p.h * 0.28f) p.quad({x, foot - up}, {x + half * 0.17f, foot - up * 0.83f}, {x, foot - up * 0.78f}, {x - half * 0.17f, foot - up * 0.83f}, p.solid(mix(p.art.a, hex(0xffffff), 0.6f), 0.7f));
        }
        p.rect(0, foot, p.w, p.h - foot + 2, c);
    }
}

/// Curtains of light: tall streaks along a slow curve.
inline void curtains(const Brush& p) {
    stars(p, 0.8f);
    for (int band = 0; band < 3; ++band) {
        const Rgb c = band == 1 ? p.art.b : p.art.a;
        for (float x = 0; x < p.w; x += 5) {
            const float t = x / p.w, foot = p.h * (0.42f + 0.13f * static_cast<float>(band)) + std::sin(t * 5.2f + static_cast<float>(band) * 2.1f) * p.h * 0.09f;
            const float up = p.h * (0.2f + 0.16f * std::sin(t * 23 + static_cast<float>(band)) * std::sin(t * 7)) + rnd(static_cast<int>(x), band) * 26;
            const Rgb lit = p.ink(c, 0.42f), out = c.fade(0.0f);
            p.dl.quad(p.at(x, foot), p.at(x + 5, foot), p.at(x + 5, foot - up), p.at(x, foot - up), lit, out, p.at(x, foot), p.at(x, foot - up));
        }
    }
}

inline void confetti(const Brush& p) {
    static constexpr std::uint32_t more[] = {0xffd23f, 0x3bceac, 0x7b61ff};
    for (int i = 0, n = p.per(6000, 200); i < n; ++i) {
        const Rgb c = i % 5 == 0 ? p.art.a : i % 5 == 1 ? p.art.b : hex(more[i % 5 - 2]);
        const float x = rnd(i, 1) * p.w, y = rnd(i, 2) * p.h;
        if (i % 4 == 0) p.dot(x, y, 2.6f, p.ink(c));
        else p.turned(x, y, 4 + rnd(i, 3) * 5, 10, rnd(i, 4) * 3.14f, p.ink(c));
    }
}

/// A comic's dots, large in one corner and gone by the other.
inline void halftone(const Brush& p) {
    const float far = std::hypot(p.w, p.h) * 0.72f;
    int row = 0;
    for (float y = 0; y < p.h; y += 11, ++row)
        for (float x = row % 2 ? 6.5f : 0.0f; x < p.w; x += 13) {
            const float r = 6.0f * (1 - std::hypot(p.w - x, p.h - y) / far);
            if (r > 0.6f) p.dot(x, y, r, p.ink(p.art.a, 0.9f));
        }
}

inline void embers(const Brush& p) {
    for (int i = 0, n = p.per(4600, 260); i < n; ++i) {
        const float up = rnd(i, 2) * rnd(i, 5), x = rnd(i, 1) * p.w, y = p.h * (1 - up), r = 0.8f + rnd(i, 3) * 2.2f * (1 - up);
        const Rgb c = rnd(i, 4) > 0.5f ? p.art.a : p.art.b;
        p.dot(x, y, r * 3, p.ink(c, 0.14f));
        p.dot(x, y, r, p.ink(c, 1.2f * (1 - up * 0.6f)));
    }
}

inline void hearts(const Brush& p) {
    for (int i = 0, n = p.per(14000, 80); i < n; ++i) {
        const float x = rnd(i, 1) * p.w, y = rnd(i, 2) * p.h, s = 3 + rnd(i, 3) * 8;
        const Rgb c = p.solid(i % 3 ? p.art.a : p.art.b, 0.4f + 0.6f * rnd(i, 4));
        p.dot(x - s * 0.48f, y, s * 0.56f, c);
        p.dot(x + s * 0.48f, y, s * 0.56f, c);
        p.quad({x, y - s * 0.3f}, {x + s * 0.94f, y + s * 0.3f}, {x, y + s * 1.25f}, {x - s * 0.94f, y + s * 0.3f}, c);
    }
}

inline void stripes(const Brush& p) {
    // along the foot and the top, as on a barrier; the middle is for reading
    for (const float y : {0.0f, p.h - 30})
        for (float x = -40; x < p.w + 40; x += 44) p.quad({x + 20, y}, {x + 42, y}, {x + 22, y + 30}, {x, y + 30}, p.ink(p.art.a, 1.3f));
    for (float x = -p.h; x < p.w; x += 90) p.line(x + p.h, 30, x, p.h - 30, 12, p.ink(p.art.b, 0.09f));
}

inline void rays(const Brush& p) {
    // light through a window, from beyond the corner
    const float cx = p.w * 0.94f, cy = -p.h * 0.12f, r = (p.w + p.h) * 1.2f;
    for (int i = 0; i < 9; ++i) {
        const float a = 1.62f + static_cast<float>(i) * 0.175f + rnd(i, 1) * 0.05f, b = a + 0.05f + rnd(i, 2) * 0.09f;
        const Vec2 c{cx, cy}, q{cx + std::cos(a) * r, cy + std::sin(a) * r}, s{cx + std::cos(b) * r, cy + std::sin(b) * r};
        p.quad(c, q, s, c, p.ink(i % 3 ? p.art.a : p.art.b, 0.4f + 0.3f * rnd(i, 3)));
    }
}

/// Thin beams from two lamps on the floor, with a glow around each.
inline void beams(const Brush& p) {
    for (int lamp = 0; lamp < 2; ++lamp) {
        const float cx = p.w * (lamp ? 0.86f : 0.3f), cy = p.h * 1.04f, r = p.w + p.h;
        for (int i = 0; i < 11; ++i) {
            const float t = -1.5708f + (static_cast<float>(i) - 5) * 0.16f + (lamp ? -0.22f : 0.18f);
            const float x = cx + std::cos(t) * r, y = cy + std::sin(t) * r;
            const Rgb c = lamp ? p.art.b : p.art.a;
            p.line(cx, cy, x, y, 7, p.ink(c, 0.1f));
            p.line(cx, cy, x, y, 1.5f, p.ink(c, 0.95f));
        }
    }
}

/// A map's height lines.
inline void contours(const Brush& p) {
    for (int hill = 0; hill < 3; ++hill) {
        const float cx = p.w * (0.2f + 0.33f * static_cast<float>(hill)), cy = p.h * (hill % 2 ? 0.28f : 0.72f);
        for (int ring = 1; ring <= 8; ++ring) {
            Vec2 was{};
            for (int s = 0; s <= 48; ++s) {
                const float t = static_cast<float>(s % 48) / 48 * 6.2832f;
                const float r = static_cast<float>(ring) * 25 * (1 + 0.16f * std::sin(t * 3 + static_cast<float>(hill)) + 0.09f * std::sin(t * 5 + static_cast<float>(ring) * 0.3f));
                const Vec2 now{cx + std::cos(t) * r * 1.35f, cy + std::sin(t) * r};
                if (s) p.line(was.x, was.y, now.x, now.y, ring % 4 ? 1.0f : 1.9f, p.ink(ring % 4 ? p.art.a : p.art.b, 0.8f));
                was = now;
            }
        }
    }
}

/// A ringed planet among the stars.
inline void planet(const Brush& p) {
    stars(p);
    const float r = std::min(p.w, p.h) * 0.19f, cx = p.w * 0.68f, cy = p.h * 0.46f;
    const auto half_ring = [&](float from) {
        for (const float wide : {1.55f, 1.75f, 2.0f}) {
            Vec2 was{};
            for (int s = 0; s <= 32; ++s) {
                const float t = from + static_cast<float>(s) / 32 * 3.1416f, x = std::cos(t) * r * wide, y = std::sin(t) * r * wide * 0.26f;
                const Vec2 now{cx + x * 0.94f + y * 0.34f, cy - x * 0.34f + y * 0.94f};
                if (s) p.line(was.x, was.y, now.x, now.y, r * 0.055f, p.solid(p.art.b, wide > 1.6f && wide < 1.9f ? 0.55f : 0.95f));
                was = now;
            }
        }
    };
    half_ring(3.1416f);
    for (float y = -r; y < r; y += 1.5f) {
        const float half = std::sqrt(std::max(r * r - y * y, 0.0f));
        p.rect(cx - half, cy + y, half * 2, 1.55f, p.solid(p.art.a, 0.75f + 0.25f * std::sin(y / r * 9)));
    }
    half_ring(0);
}

/// A few invaders, in rows as they come.
inline void arcade(const Brush& p) {
    static constexpr std::uint16_t kinds[2][8] = {{0x104, 0x088, 0x1fc, 0x376, 0x7ff, 0x5fd, 0x505, 0x0d8}, {0x070, 0x1fc, 0x3fe, 0x336, 0x3fe, 0x0d8, 0x124, 0x252}};
    std::vector<DrawList::RectFill> all;
    const float px_ = 3.2f;
    int row = 0;
    for (float y = 40; y < p.h * 0.6f; y += 78, ++row)
        for (float x = row % 2 ? 84.0f : 26.0f; x < p.w - 40; x += 116)
            for (int r = 0; r < 8; ++r)
                for (int c = 0; c < 11; ++c)
                    if (kinds[row % 2][r] >> (10 - c) & 1)
                        all.push_back({Rect{{(x + static_cast<float>(c) * px_) * p.k, (y + static_cast<float>(r) * px_) * p.k}, Vec2{px_ * p.k}}, p.ink(row % 3 == 1 ? p.art.b : p.art.a, 0.75f)});
    p.dl.fill_rects(all, p.o);
    const float cx = p.w * 0.55f;
    p.rect(cx - 18, p.h - 30, 36, 9, p.ink(p.art.b));
    p.rect(cx - 3, p.h - 38, 6, 9, p.ink(p.art.b));
    p.rect(cx - 1, p.h * 0.76f, 2, 16, p.ink(p.art.b));
}

inline void paint(DrawList& dl, const Rect& r, const void* data) {
    const Art& a = *static_cast<const Art*>(data);
    const render::CanvasContext* cx = render::canvas_context(dl);
    const float across = cx && cx->frame.size.x > 0 ? cx->frame.size.x : r.width();
    if (across <= 0 || r.height() <= 0) return;
    const float small = std::clamp(across / 1000, 0.4f, 1.25f), k = r.width() / across * small;
    const Brush p{dl, r.origin, k, r.width() / k, r.height() / k, a};
    switch (a.scene) {
        case Scene::none: break;
        case Scene::stars: stars(p); break;
        case Scene::sunset: sunset(p); break;
        case Scene::rain: rain(p); break;
        case Scene::scanlines: scanlines(p); break;
        case Scene::petals: petals(p); break;
        case Scene::snow: snow(p); break;
        case Scene::bubbles: bubbles(p); break;
        case Scene::skyline: skyline(p); break;
        case Scene::blueprint: blueprint(p); break;
        case Scene::circuit: circuit(p); break;
        case Scene::waves: waves(p); break;
        case Scene::mountains: mountains(p); break;
        case Scene::curtains: curtains(p); break;
        case Scene::confetti: confetti(p); break;
        case Scene::halftone: halftone(p); break;
        case Scene::embers: embers(p); break;
        case Scene::hearts: hearts(p); break;
        case Scene::stripes: stripes(p); break;
        case Scene::rays: rays(p); break;
        case Scene::beams: beams(p); break;
        case Scene::contours: contours(p); break;
        case Scene::planet: planet(p); break;
        case Scene::arcade: arcade(p); break;
    }
}

}  // namespace scenes

/// What's behind the panes of `L`, back to front, each filling its parent:
/// the wash (else the window's colour), and the scene.
[[nodiscard]] inline std::vector<Node> backdrop_layers(const Look& L) {
    std::vector<Node> out;
    for (const Fill& f : L.backdrop()) {
        Node ground = (box() | size(pct(100), pct(100)) | absolute(0, 0)).build();
        ground.style().fill = f;
        out.push_back(std::move(ground));
    }
    if (L.fx.scene != Scene::none && L.fx.see_through()) {
        const Rgb mid = hex(L.fx.wash[1]);
        const scenes::Art art{L.fx.scene, hex(L.fx.ink[0]), hex(L.fx.ink[1]), L.dark ? mid : mix(hex(0xffffff), mid, L.fx.wash_alpha), L.fx.scene_alpha};
        Style s;
        s.layout.position = Positioning::absolute;
        s.layout.width = pct(100);
        s.layout.height = pct(100);
        out.push_back(Node::make_canvas(&scenes::paint, std::make_shared<const scenes::Art>(art), std::move(s)));
    }
    return out;
}

}  // namespace nx::kit::ui
