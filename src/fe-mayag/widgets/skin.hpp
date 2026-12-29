// SPDX-License-Identifier: MIT
#pragma once
// skin.hpp — themes
//
// A theme is split the way GTK2 split it:
//
//   * an ENGINE draws the controls (the shape of a button, a check box, a
//     scrollbar, a tab, a menu item). Engines are code: one `switch` arm per
//     control in controls.hpp / menu.hpp / listview.hpp.
//   * a SKIN is data: which engine, the colour scheme (light and dark) and
//     a few metrics. Most new themes are just a new Skin in skins() — a
//     colour scheme on an existing engine, the way Clearlooks-Olive or
//     Human were colour schemes on the Clearlooks engine.
//
// Engines:
//
//   clearlooks  GTK2's GNOME 2 look: bevelled gradient buttons with dark
//               rounded borders, white check boxes with a dark tick, boxed
//               notebook tabs, the tinted scrollbar slider with steppers,
//               etched separators, yellow tooltips.
//   adwaita     the flatter GTK3-era look: thin borders, accent-filled
//               checks, underlined tabs, plain scrollbars.
//
// shade() is the engines' colour arithmetic (ge_shade_color): scale a
// colour's lightness and saturation in HLS. Every derived colour comes from
// the scheme through it, so a scheme of eight colours is a whole theme.

#include "palette.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace nx::kit::ui {

/// The theme colours, named after GTK's colour scheme keys.
struct Chrome {
    Rgb bg;          ///< bg_color: windows, dialogs, the menu bar, buttons
    Rgb fg;          ///< fg_color
    Rgb base;        ///< base_color: entries, lists, menus
    Rgb text;        ///< text_color
    Rgb selected_bg; ///< selected_bg_color: the accent
    Rgb selected_fg; ///< selected_fg_color
    Rgb borders;     ///< frames, rules
    Rgb dim;         ///< insensitive text, dim labels
    Rgb tooltip_bg;
    Rgb tooltip_fg;
    Rgb destructive; ///< .destructive-action
    Rgb throttle;    ///< the throttle meter
    Rgb accent_ink{};///< the accent as text or a mark on the window (make_legible)
    friend bool operator==(const Chrome&, const Chrome&) = default;
};

/// ge_shade_color: lightness and saturation times k, in HLS.
[[nodiscard]] inline Rgb shade(Rgb c, float k) {
    float r = c.c0, g = c.c1, b = c.c2;
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    float l = (mx + mn) / 2, s = 0, h = 0;
    if (mx != mn) {
        const float d = mx - mn;
        s = l <= 0.5f ? d / (mx + mn) : d / (2 - mx - mn);
        if (r == mx) h = (g - b) / d;
        else if (g == mx) h = 2 + (b - r) / d;
        else h = 4 + (r - g) / d;
        h *= 60;
        if (h < 0) h += 360;
    }
    l = std::clamp(l * k, 0.0f, 1.0f);
    s = std::clamp(s * k, 0.0f, 1.0f);
    if (s == 0) return Rgb{l, l, l, c.a};
    const float m2 = l <= 0.5f ? l * (1 + s) : l + s - l * s, m1 = 2 * l - m2;
    const auto ch = [&](float hue) {
        hue = std::fmod(hue + 360.0f, 360.0f);
        if (hue < 60) return m1 + (m2 - m1) * hue / 60;
        if (hue < 180) return m2;
        if (hue < 240) return m1 + (m2 - m1) * (240 - hue) / 60;
        return m1;
    };
    return Rgb{ch(h + 120), ch(h), ch(h - 120), c.a};
}

/// clearlooks: GTK2's bevels; adwaita: GTK3's flat look; modern: rounded,
/// soft and roomy (raised buttons, accent checks and switches, segmented
/// tabs, floating menus, thin scrollbars)
enum class Engine { clearlooks, adwaita, modern };

/// A colour scheme in a dozen colours, the way editor themes are given:
/// the backgrounds, the text, the eight hues and the accent. Chrome and the
/// chat palette are both derived from it (chrome_of, palette_of), so a new
/// theme is one Scheme per mode.
struct Scheme {
    std::uint32_t bg;       ///< the chat box, lists, entries
    std::uint32_t panel;    ///< window chrome: dialogs, the menu bar, buttons
    std::uint32_t line;     ///< raised surfaces: selections, tooltips
    std::uint32_t dim;      ///< comments: insensitive text, timestamps
    std::uint32_t fg;       ///< the text
    std::uint32_t red, orange, yellow, green, cyan, blue, magenta, pink;
    std::uint32_t accent;   ///< the selection and focus colour
};

/// Relative luminance of an sRGB colour, near enough to pick a contrast.
[[nodiscard]] constexpr float luma(Rgb c) { return 0.2126f * c.c0 + 0.7152f * c.c1 + 0.0722f * c.c2; }
[[nodiscard]] constexpr bool is_dark(const Scheme& s) { return luma(hex(s.bg)) < 0.45f; }

/// The window colours of a scheme.
[[nodiscard]] inline Chrome chrome_of(const Scheme& s) {
    const bool d = is_dark(s);
    const Rgb bg = hex(s.bg), panel = hex(s.panel), fg = hex(s.fg), acc = hex(s.accent);
    const Rgb on_acc = luma(acc) > 0.55f ? (d ? bg : hex(0x111111)) : hex(0xffffff);
    return Chrome{.bg = panel, .fg = fg, .base = bg, .text = fg, .selected_bg = acc, .selected_fg = on_acc,
                  .borders = d ? mayag::mix(panel, hex(0x000000), 0.38f) : mayag::mix(panel, fg, 0.24f),
                  .dim = hex(s.dim), .tooltip_bg = hex(s.line), .tooltip_fg = fg,
                  .destructive = hex(s.red), .throttle = hex(s.yellow)};
}

/// The chat palette of a scheme: the 16 mIRC colours in its hues, its own
/// text and box, the tab and marker colours.
[[nodiscard]] inline Palette palette_of(const Scheme& s) {
    const bool d = is_dark(s);
    const Rgb white = hex(0xffffff), black = hex(0x000000);
    const auto lift = [&](std::uint32_t c, std::uint32_t toward) {   // the "light" mIRC variants
        return d ? mayag::mix(hex(c), white, 0.28f) : mayag::mix(hex(c), hex(toward), 0.35f);
    };
    const Rgb fg = hex(s.fg);
    const std::array<Rgb, 16> mirc{
        d ? mayag::mix(fg, white, 0.4f) : hex(s.line),         // 0 white
        d ? hex(s.line) : mayag::mix(fg, black, 0.3f),         // 1 black
        hex(s.blue), hex(s.green), hex(s.red),
        mayag::mix(mayag::mix(hex(s.orange), hex(s.red), 0.5f), d ? fg : black, 0.25f),   // 5 brown
        hex(s.magenta), hex(s.orange), hex(s.yellow),
        lift(s.green, s.cyan), hex(s.cyan), lift(s.cyan, s.blue), lift(s.blue, s.cyan),
        hex(s.pink), hex(s.dim), mayag::mix(hex(s.dim), fg, 0.5f)};
    Palette p;
    for (std::size_t i = 0; i < 16; ++i) { p.c[i] = mirc[i]; p.c[i + 16] = mirc[i]; }
    p.c[COL_MARK_BG]  = mayag::mix(hex(s.bg), hex(s.accent), d ? 0.45f : 0.32f);
    p.c[COL_MARK_FG]  = d ? mayag::mix(fg, white, 0.6f) : mayag::mix(fg, black, 0.6f);
    p.c[COL_FG]       = fg;
    p.c[COL_BG]       = hex(s.bg);
    p.c[COL_MARKER]   = hex(s.orange);
    p.c[COL_NEW_DATA] = hex(s.blue);
    p.c[COL_HILIGHT]  = hex(s.pink);
    p.c[COL_NEW_MSG]  = hex(s.orange);
    p.c[COL_AWAY]     = hex(s.dim);
    p.c[COL_SPELL]    = hex(s.red);
    return p;
}

/// The glass and the neon of a theme, per mode.
struct Fx {
    float glass = 1.0f;     ///< the panes' opacity; below 1 the window sees through (macOS) and the wash shows
    float glow  = 0.0f;     ///< 0..1: focus, selection, badges and accents shine in their colour
    std::array<std::uint32_t, 3> wash{};   ///< the window behind the panes: the middle colour, lit by the others from two corners (all 0: the panel colour)
    float wash_alpha = 1.0f;
    float blur  = 28.0f;    ///< how far the desktop behind is blurred (points)
    [[nodiscard]] bool has_wash() const { return wash[0] != 0 || wash[1] != 0 || wash[2] != 0; }
    [[nodiscard]] float corner_alpha() const { return std::min(wash_alpha * 1.3f, 1.0f); }   ///< the corner lights, at their source
    [[nodiscard]] bool see_through() const { return glass < 1.0f; }
    friend bool operator==(const Fx&, const Fx&) = default;
};

struct Skin {
    std::string_view id;      ///< the name in settings and on the command line
    std::string_view name;    ///< what the theme menu shows
    Engine engine = Engine::clearlooks;
    Chrome light{}, dark{};
    float radius = 3;         ///< buttons, entries, tabs
    float control_h = 27;     ///< buttons, entries, combos (logical px)
    float scrollbar_w = 15;   ///< classic scrollbars
    float check_size = 13;    ///< check and radio indicators
    bool  colorize_scrollbar = true;   ///< clearlooks: the slider in the accent
    /// the chat colours, when the theme brings its own (else the classic
    /// light / dark palettes)
    std::optional<Palette> pal_light{}, pal_dark{};
    bool from_scheme = false;   ///< an editor colour scheme (the menu groups them)
    bool compact = false;       ///< tighter: rows, menus, the chat's groups, the input
    Fx   fx_light{}, fx_dark{};  ///< glass and glow (the neon themes)
    bool neon = false;          ///< one of the glass-and-neon themes (the menu groups them)
};

/// A theme made from a light and a dark Scheme, drawn by `engine`.
[[nodiscard]] inline Skin scheme_skin(std::string_view id, std::string_view name, const Scheme& light, const Scheme& dark,
                                      Engine engine = Engine::modern, float radius = 6, bool compact = false) {
    const bool m = engine == Engine::modern;
    return Skin{.id = id, .name = name, .engine = engine, .light = chrome_of(light), .dark = chrome_of(dark),
                .radius = radius, .control_h = m ? (compact ? 26.0f : 30.0f) : 26.0f, .scrollbar_w = m ? (compact ? 10.0f : 12.0f) : 13.0f,
                .check_size = m ? (compact ? 15.0f : 16.0f) : 14.0f,
                .colorize_scrollbar = engine == Engine::clearlooks,
                .pal_light = palette_of(light), .pal_dark = palette_of(dark), .from_scheme = true, .compact = compact};
}
/// A GTK2-era colour scheme on the Clearlooks engine: the window colours
/// and accent change, the chat keeps the classic palette.
[[nodiscard]] inline Skin gtk2_skin(std::string_view id, std::string_view name, std::uint32_t bg, std::uint32_t accent,
                                    std::uint32_t dark_bg, std::uint32_t dark_accent, float radius = 3,
                                    std::uint32_t tooltip = 0xf5f5b5) {
    const Rgb b = hex(bg), db = hex(dark_bg);
    // the classic chat colours, the selection (tree, user list, chat) in the accent
    Palette pl = Palette::light(), pd = Palette::dark();
    pl.c[COL_MARK_BG] = shade(hex(accent), 0.8f);
    pl.c[COL_MARK_FG] = hex(0xffffff);
    pd.c[COL_MARK_BG] = shade(hex(dark_accent), 0.85f);
    pd.c[COL_MARK_FG] = hex(0xffffff);
    return Skin{.id = id, .name = name, .engine = Engine::clearlooks,
                .light = {.bg = b, .fg = hex(0x000000), .base = hex(0xffffff), .text = hex(0x1a1a1a),
                          .selected_bg = hex(accent), .selected_fg = hex(0xffffff), .borders = shade(b, 0.62f),
                          .dim = shade(b, 0.62f), .tooltip_bg = hex(tooltip), .tooltip_fg = hex(0x000000),
                          .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
                .dark = {.bg = db, .fg = hex(0xeeeeec), .base = shade(db, 0.72f), .text = hex(0xeeeeec),
                         .selected_bg = hex(dark_accent), .selected_fg = hex(0xffffff), .borders = shade(db, 0.55f),
                         .dim = shade(db, 2.2f), .tooltip_bg = shade(db, 0.8f), .tooltip_fg = hex(0xeeeeec),
                         .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
                .radius = radius, .pal_light = pl, .pal_dark = pd};
}

/// A glass-and-neon theme: a Scheme per mode plus how see-through and how
/// bright it is.
[[nodiscard]] inline Skin glow_skin(std::string_view id, std::string_view name, const Scheme& light, const Scheme& dark,
                                   const Fx& fx_light, const Fx& fx_dark) {
    Skin s = scheme_skin(id, name, light, dark, Engine::modern, 2, true);
    s.fx_light = fx_light;
    s.fx_dark = fx_dark;
    s.neon = true;
    return s;
}

/// Every theme has the same layout: the modern engine, compact, square.
/// Themes are colours only (window and chat), so switching never moves a thing.
inline void unify(Skin& s) {
    if (s.engine != Engine::modern) return;   // Clearlooks and its kin: HexChat's own layout
    s.engine = Engine::modern;
    s.compact = true;
    s.radius = 2;
    s.control_h = 26;
    s.scrollbar_w = 10;
    s.check_size = 15;
    s.colorize_scrollbar = false;
}

// ── legibility ──────────────────────────────────────────────────────────
//
// A scheme says what its colours are, not what they end up on: its comment
// grey is a hint on a card, its yellow a nick on white. So every theme goes
// through make_legible() once, which moves a colour that can't be read there
// in lightness only (its hue stays) until it can. One that reads is left
// alone. tests/gui-smoke.sh checks every theme in both modes.

inline constexpr float ink_contrast = 4.5f;     ///< text (WCAG AA)
inline constexpr float quiet_contrast = 3.5f;   ///< timestamps, disabled things: quiet on purpose
inline constexpr float hue_contrast = 3.5f;     ///< nicks and mIRC colours: a scheme keeps its character
inline constexpr float fill_contrast = 3.5f;    ///< a button's label, in bold shapes on the accent

/// The least contrast `c` has on any of `on`.
[[nodiscard]] inline float least_contrast(Rgb c, std::span<const Rgb> on) {
    float r = 21.0f;
    for (const Rgb g : on) r = std::min(r, mayag::contrast_ratio(c, g));
    return r;
}
/// `c`, or the nearest lightness of it that reads on all of `on`.
[[nodiscard]] inline Rgb legible_on(Rgb c, std::span<const Rgb> on, float target) {
    for (int pass = 0; pass < 4 && least_contrast(c, on) < target; ++pass)
        for (const Rgb g : on) c = mayag::legible(c, g, target);
    return c;
}

/// What the window's text is drawn on: the chrome, lists, cards, and where
/// the glass lets the wash through.
[[nodiscard]] inline std::vector<Rgb> grounds_of(const Chrome& k, const Fx& fx) {
    const bool d = luma(k.base) < 0.45f;
    std::vector<Rgb> on{k.bg, k.base, d ? mayag::mix(k.bg, k.fg, 0.06f) : mayag::mix(k.bg, hex(0xffffff), 0.8f)};
    if (fx.has_wash() && fx.see_through())
        for (const std::uint32_t w : fx.wash) on.push_back(mayag::mix(k.bg, hex(w), (1.0f - fx.glass) * fx.corner_alpha()));
    return on;
}

inline void make_legible(Chrome& k, Palette& p, const Fx& fx, Engine engine) {
    // the accent under its label. GTK2's selections are white on the accent, so there the accent gives way
    if (engine == Engine::clearlooks && luma(k.selected_fg) > 0.9f) {
        for (int i = 0; i < 40 && mayag::contrast_ratio(k.selected_fg, k.selected_bg) < fill_contrast; ++i) k.selected_bg = shade(k.selected_bg, 0.98f);
    } else if (mayag::contrast_ratio(k.selected_fg, k.selected_bg) < fill_contrast) {
        const Rgb light = hex(0xffffff), dark = hex(0x111111);
        k.selected_fg = mayag::contrast_ratio(light, k.selected_bg) >= mayag::contrast_ratio(dark, k.selected_bg) ? light : dark;
    }
    // white is written on it
    for (int i = 0; i < 40 && mayag::contrast_ratio(hex(0xffffff), k.destructive) < ink_contrast; ++i) k.destructive = mayag::mix(k.destructive, hex(0x000000), 0.04f);

    const std::vector<Rgb> on = grounds_of(k, fx);
    k.fg = legible_on(k.fg, on, ink_contrast);
    k.text = legible_on(k.text, on, ink_contrast);
    k.dim = legible_on(k.dim, on, quiet_contrast);
    k.accent_ink = legible_on(k.selected_bg, on, ink_contrast);
    const std::array<Rgb, 1> tip{k.tooltip_bg};
    k.tooltip_fg = legible_on(k.tooltip_fg, tip, ink_contrast);

    // the chat, and the side panes a shade off it
    std::vector<Rgb> chat{p.bg(), mayag::mix(p.bg(), p.fg(), 0.035f)};
    if (fx.has_wash() && fx.see_through())
        for (const std::uint32_t w : fx.wash) chat.push_back(mayag::mix(p.bg(), hex(w), (1.0f - fx.glass) * fx.corner_alpha()));
    p.c[COL_FG] = legible_on(p.c[COL_FG], chat, ink_contrast);
    for (std::size_t i = 0; i < 32; ++i)
        if (i % 16 > 1) p.c[i] = legible_on(p.c[i], chat, hue_contrast);     // 0 and 1 are white and black
    for (const int i : {COL_MARKER, COL_NEW_DATA, COL_HILIGHT, COL_NEW_MSG, COL_AWAY, COL_SPELL})
        p.c[static_cast<std::size_t>(i)] = legible_on(p.c[static_cast<std::size_t>(i)], chat, hue_contrast);
    // GTK2's selections are white on the accent, here too: the accent gives way
    if (engine == Engine::clearlooks && luma(p.c[COL_MARK_FG]) > 0.9f)
        for (int i = 0; i < 40 && mayag::contrast_ratio(p.c[COL_MARK_FG], p.c[COL_MARK_BG]) < ink_contrast; ++i) p.c[COL_MARK_BG] = shade(p.c[COL_MARK_BG], 0.98f);
    const std::array<Rgb, 1> mark{p.mark_bg()};
    p.c[COL_MARK_FG] = legible_on(p.c[COL_MARK_FG], mark, ink_contrast);
}

/// Every theme there is.
[[nodiscard]] inline std::span<const Skin> skins() {
    static const std::vector<Skin> all = [] {
    std::vector<Skin> v{
        // Frost: cool blue-greys and an ice-blue accent, compact
        scheme_skin("frost", "Frost",
            {0xfbfcfd, 0xf0f3f6, 0xe2e7ed, 0x7d8896, 0x1b232d, 0xdc3545, 0xe5702a, 0xb07d00, 0x1f9d6b, 0x0a96b0, 0x1f74e8, 0x7c5ce0, 0xc93d8a, 0x1f74e8},
            {0x0f1318, 0x141920, 0x1e252e, 0x667180, 0xd5dde6, 0xff6b74, 0xff9f5a, 0xf2cc5c, 0x4fd49a, 0x52d3eb, 0x66b3ff, 0xb39dff, 0xff85c8, 0x4aa8ff},
            Engine::modern, 2, true),
        // Indigo: roomier
        scheme_skin("indigo", "Indigo",
            {0xffffff, 0xf4f5f8, 0xe9ebf1, 0x8a8f9c, 0x1f2330, 0xe5484d, 0xe8830c, 0xb8860b, 0x2f9e64, 0x0e9fb0, 0x3b7ef6, 0x8b5cf6, 0xd9468f, 0x5b5cf0},
            {0x1a1c22, 0x202329, 0x2c3039, 0x7c8291, 0xe3e5ea, 0xff6369, 0xffa94d, 0xf5d565, 0x4cc38a, 0x3dd6e0, 0x6aa6ff, 0xa78bfa, 0xf472b6, 0x7c7ff5}),

        // ── classic desktop looks ──
        {.id = "clearlooks", .name = "Clearlooks", .engine = Engine::clearlooks,
         .light = {.bg = hex(0xedeceb), .fg = hex(0x000000), .base = hex(0xffffff), .text = hex(0x1a1a1a),
                   .selected_bg = hex(0x86abd9), .selected_fg = hex(0xffffff), .borders = hex(0x9d9a97),
                   .dim = hex(0x9b9895), .tooltip_bg = hex(0xf5f5b5), .tooltip_fg = hex(0x000000),
                   .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .dark = {.bg = hex(0x3c3b37), .fg = hex(0xeeeeec), .base = hex(0x2a2a28), .text = hex(0xeeeeec),
                  .selected_bg = hex(0x5d7fae), .selected_fg = hex(0xffffff), .borders = hex(0x23221f),
                  .dim = hex(0x8a8884), .tooltip_bg = hex(0x2b2b28), .tooltip_fg = hex(0xeeeeec),
                  .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)}},
        {.id = "adwaita", .name = "Adwaita", .engine = Engine::adwaita,
         .light = {.bg = hex(0xf6f5f4), .fg = hex(0x2e3436), .base = hex(0xffffff), .text = hex(0x000000),
                   .selected_bg = hex(0x3584e4), .selected_fg = hex(0xffffff), .borders = hex(0xcdc7c2),
                   .dim = hex(0x929595), .tooltip_bg = hex(0xf6f5f4), .tooltip_fg = hex(0x2e3436),
                   .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .dark = {.bg = hex(0x353535), .fg = hex(0xeeeeec), .base = hex(0x2d2d2d), .text = hex(0xffffff),
                  .selected_bg = hex(0x15539e), .selected_fg = hex(0xffffff), .borders = hex(0x1b1b1b),
                  .dim = hex(0x919190), .tooltip_bg = hex(0x353535), .tooltip_fg = hex(0xeeeeec),
                  .destructive = hex(0xc01c28), .throttle = hex(0xe5a50a)},
         .radius = 3, .control_h = 25, .scrollbar_w = 14, .check_size = 13, .colorize_scrollbar = false},

        // ── GTK2-era colour schemes on the Clearlooks engine ──
        gtk2_skin("clearlooks-olive", "Clearlooks Olive", 0xeae8e3, 0x8fa060, 0x3b3a35, 0x7b8c4c),
        gtk2_skin("human", "Human", 0xefebe7, 0xd1940c, 0x3a3632, 0xb57d0a),
        gtk2_skin("ambiance", "Ambiance", 0xf2f1f0, 0xf07746, 0x3c3b37, 0xf07746),
        gtk2_skin("bluecurve", "Bluecurve", 0xe9e9e9, 0x4a6ea9, 0x34363a, 0x4a6ea9, 4),
        gtk2_skin("raleigh", "Raleigh", 0xdcdad5, 0x4b6983, 0x3a3a37, 0x4b6983, 0, 0xffffbf),

        // ── editor colour schemes: the window and the chat colours ──
        scheme_skin("solarized", "Solarized",
            {0xfdf6e3, 0xeee8d5, 0xe4ddc8, 0x93a1a1, 0x586e75, 0xdc322f, 0xcb4b16, 0xb58900, 0x859900, 0x2aa198, 0x268bd2, 0x6c71c4, 0xd33682, 0x268bd2},
            {0x002b36, 0x073642, 0x0b4554, 0x586e75, 0x93a1a1, 0xdc322f, 0xcb4b16, 0xb58900, 0x859900, 0x2aa198, 0x268bd2, 0x6c71c4, 0xd33682, 0x268bd2}),
        scheme_skin("gruvbox", "Gruvbox",
            {0xfbf1c7, 0xebdbb2, 0xd5c4a1, 0x928374, 0x3c3836, 0x9d0006, 0xaf3a03, 0xb57614, 0x79740e, 0x427b58, 0x076678, 0x8f3f71, 0xb16286, 0x458588},
            {0x282828, 0x32302f, 0x504945, 0x928374, 0xebdbb2, 0xfb4934, 0xfe8019, 0xfabd2f, 0xb8bb26, 0x8ec07c, 0x83a598, 0xb16286, 0xd3869b, 0x458588}, Engine::modern, 3),
        scheme_skin("catppuccin", "Catppuccin",
            {0xeff1f5, 0xe6e9ef, 0xccd0da, 0x8c8fa1, 0x4c4f69, 0xd20f39, 0xfe640b, 0xdf8e1d, 0x40a02b, 0x179299, 0x1e66f5, 0x8839ef, 0xea76cb, 0x8839ef},
            {0x1e1e2e, 0x181825, 0x313244, 0x6c7086, 0xcdd6f4, 0xf38ba8, 0xfab387, 0xf9e2af, 0xa6e3a1, 0x94e2d5, 0x89b4fa, 0xcba6f7, 0xf5c2e7, 0xcba6f7}, Engine::modern, 8),
        scheme_skin("tokyo-night", "Tokyo Night",
            {0xe1e2e7, 0xd0d5e3, 0xc4c8da, 0x848cb5, 0x3760bf, 0xf52a65, 0xb15c00, 0x8c6c3e, 0x587539, 0x007197, 0x2e7de9, 0x9854f1, 0xd6409f, 0x2e7de9},
            {0x1a1b26, 0x16161e, 0x292e42, 0x565f89, 0xc0caf5, 0xf7768e, 0xff9e64, 0xe0af68, 0x9ece6a, 0x7dcfff, 0x7aa2f7, 0xbb9af7, 0xf58cc0, 0x7aa2f7}, Engine::modern, 6),
        scheme_skin("nord", "Nord",
            {0xeceff4, 0xe5e9f0, 0xd8dee9, 0x7b88a1, 0x2e3440, 0xbf616a, 0xd08770, 0xc99a3b, 0x7a9a5c, 0x4f97a8, 0x5e81ac, 0xb48ead, 0xb0688f, 0x5e81ac},
            {0x2e3440, 0x3b4252, 0x434c5e, 0x616e88, 0xd8dee9, 0xbf616a, 0xd08770, 0xebcb8b, 0xa3be8c, 0x88c0d0, 0x81a1c1, 0xb48ead, 0xc895bf, 0x88c0d0}, Engine::modern, 4),
        scheme_skin("dracula", "Dracula",
            {0xfffbeb, 0xf5efd6, 0xe6dfc4, 0x6c664b, 0x1f1f1f, 0xcb3a2a, 0xa34d14, 0x846e15, 0x14710a, 0x036a96, 0x2f5fb3, 0x644ac9, 0xa3144d, 0x644ac9},
            {0x282a36, 0x21222c, 0x44475a, 0x6272a4, 0xf8f8f2, 0xff5555, 0xffb86c, 0xf1fa8c, 0x50fa7b, 0x8be9fd, 0x6d8bf5, 0xbd93f9, 0xff79c6, 0xbd93f9}, Engine::modern, 6),
        scheme_skin("one", "One",
            {0xfafafa, 0xf0f0f1, 0xe5e5e6, 0xa0a1a7, 0x383a42, 0xe45649, 0x986801, 0xc18401, 0x50a14f, 0x0184bc, 0x4078f2, 0xa626a4, 0xca1243, 0x4078f2},
            {0x282c34, 0x21252b, 0x3e4451, 0x5c6370, 0xabb2bf, 0xe06c75, 0xd19a66, 0xe5c07b, 0x98c379, 0x56b6c2, 0x61afef, 0xc678dd, 0xf07fb3, 0x61afef}, Engine::modern, 4),
        scheme_skin("rose-pine", "Ros\u00e9 Pine",
            {0xfaf4ed, 0xf2e9e1, 0xdfdad9, 0x9893a5, 0x575279, 0xb4637a, 0xd7827e, 0xea9d34, 0x5f8a6e, 0x56949f, 0x286983, 0x907aa9, 0xc4678f, 0x907aa9},
            {0x191724, 0x1f1d2e, 0x26233a, 0x6e6a86, 0xe0def4, 0xeb6f92, 0xebbcba, 0xf6c177, 0xa3d9a5, 0x9ccfd8, 0x4f9cc1, 0xc4a7e7, 0xf0a6c8, 0xc4a7e7}, Engine::modern, 8),
        scheme_skin("everforest", "Everforest",
            {0xfdf6e3, 0xf4f0d9, 0xe6e2cc, 0x939f91, 0x5c6a72, 0xf85552, 0xf57d26, 0xdfa000, 0x8da101, 0x35a77c, 0x3a94c5, 0xdf69ba, 0xe66868, 0x8da101},
            {0x2d353b, 0x272e33, 0x3d484d, 0x7a8478, 0xd3c6aa, 0xe67e80, 0xe69875, 0xdbbc7f, 0xa7c080, 0x83c092, 0x7fbbb3, 0xd699b6, 0xe3a0c0, 0xa7c080}, Engine::modern, 6),
        scheme_skin("kanagawa", "Kanagawa",
            {0xf2ecbc, 0xe5ddb0, 0xd5cea3, 0x8a8980, 0x545464, 0xc84053, 0xcc6d00, 0x77713f, 0x6f894e, 0x597b75, 0x4d699b, 0x624c83, 0xb35b79, 0x4d699b},
            {0x1f1f28, 0x16161d, 0x2a2a37, 0x727169, 0xdcd7ba, 0xe46876, 0xffa066, 0xe6c384, 0x98bb6c, 0x7aa89f, 0x7e9cd8, 0x957fb8, 0xd27e99, 0x7e9cd8}, Engine::modern, 4),
        scheme_skin("github", "GitHub",
            {0xffffff, 0xf6f8fa, 0xeaeef2, 0x6e7781, 0x1f2328, 0xcf222e, 0xbc4c00, 0x9a6700, 0x1a7f37, 0x1b7c83, 0x0969da, 0x8250df, 0xbf3989, 0x0969da},
            {0x0d1117, 0x161b22, 0x21262d, 0x7d8590, 0xe6edf3, 0xff7b72, 0xffa657, 0xd29922, 0x3fb950, 0x39c5cf, 0x58a6ff, 0xbc8cff, 0xf778ba, 0x1f6feb}, Engine::modern, 6),
        scheme_skin("ayu", "Ayu",
            {0xfcfcfc, 0xf3f4f5, 0xe7e8e9, 0x8a9199, 0x5c6166, 0xf07171, 0xfa8d3e, 0xf2ae49, 0x86b300, 0x4cbf99, 0x399ee6, 0xa37acc, 0xe86fa0, 0xfa8d3e},
            {0x1f2430, 0x1c212b, 0x34455a, 0x707a8c, 0xcccac2, 0xf28779, 0xffad66, 0xffd173, 0xd5ff80, 0x95e6cb, 0x73d0ff, 0xdfbfff, 0xf29ec9, 0xffcc66}, Engine::modern, 6),
        scheme_skin("tomorrow", "Tomorrow",
            {0xffffff, 0xefefef, 0xd6d6d6, 0x8e908c, 0x4d4d4c, 0xc82829, 0xf5871f, 0xeab700, 0x718c00, 0x3e999f, 0x4271ae, 0x8959a8, 0xc34f8a, 0x4271ae},
            {0x1d1f21, 0x282a2e, 0x373b41, 0x969896, 0xc5c8c6, 0xcc6666, 0xde935f, 0xf0c674, 0xb5bd68, 0x8abeb7, 0x81a2be, 0xb294bb, 0xd699b6, 0x81a2be}, Engine::clearlooks, 3),
        scheme_skin("monokai", "Monokai",
            {0xfaf4f2, 0xede7e5, 0xe0d9d6, 0xa59fa0, 0x29242a, 0xe14775, 0xe16032, 0xcc7a0a, 0x269d69, 0x1c8ca8, 0x3b72c4, 0x7058be, 0xc94f9d, 0x7058be},
            {0x272822, 0x1e1f1c, 0x3e3d32, 0x75715e, 0xf8f8f2, 0xf92672, 0xfd971f, 0xe6db74, 0xa6e22e, 0x66d9ef, 0x66a3ef, 0xae81ff, 0xff6ac1, 0xae81ff}, Engine::modern, 4),
        scheme_skin("synthwave", "Synthwave '84",
            {0x262335, 0x241b2f, 0x34294f, 0x848bbd, 0xf0eff1, 0xfe4450, 0xff8b39, 0xfede5d, 0x72f1b8, 0x36f9f6, 0x6a9bff, 0xb893ce, 0xff7edb, 0xff7edb},
            {0x262335, 0x241b2f, 0x34294f, 0x848bbd, 0xf0eff1, 0xfe4450, 0xff8b39, 0xfede5d, 0x72f1b8, 0x36f9f6, 0x6a9bff, 0xb893ce, 0xff7edb, 0xff7edb}, Engine::modern, 8),
        scheme_skin("phosphor", "Phosphor",
            {0x0a0f0a, 0x0d150d, 0x143214, 0x3c7a3c, 0x33ff66, 0xff5555, 0xffaa33, 0xddff55, 0x33ff66, 0x66ffcc, 0x55ccff, 0xcc99ff, 0xff77cc, 0x1f8f3f},
            {0x0a0f0a, 0x0d150d, 0x143214, 0x3c7a3c, 0x33ff66, 0xff5555, 0xffaa33, 0xddff55, 0x33ff66, 0x66ffcc, 0x55ccff, 0xcc99ff, 0xff77cc, 0x1f8f3f}, Engine::clearlooks, 0),

        // ── glass and neon: see-through panes over a colour wash, glowing accents ──
        // Void: black glass, magenta and cyan light
        glow_skin("void", "Void",
            {0x05050a, 0x000000, 0x1c1a30, 0x6e6c90, 0xf0f0ff, 0xff3366, 0xff8a3d, 0xffe14d, 0x39ff9f, 0x2de2ff, 0x5c8dff, 0xc061ff, 0xff4fd8, 0xff2bd6},
            {0x05050a, 0x000000, 0x1c1a30, 0x6e6c90, 0xf0f0ff, 0xff3366, 0xff8a3d, 0xffe14d, 0x39ff9f, 0x2de2ff, 0x5c8dff, 0xc061ff, 0xff4fd8, 0xff2bd6},
            {.glass = 0.6f, .glow = 1.0f, .wash = {0x3a0a5c, 0x000000, 0x003d52}, .wash_alpha = 0.55f},
            {.glass = 0.6f, .glow = 1.0f, .wash = {0x3a0a5c, 0x000000, 0x003d52}, .wash_alpha = 0.55f}),
        // Obsidian: solid black for OLED screens, lit like a dashboard
        glow_skin("obsidian", "Obsidian",
            {0x000000, 0x000000, 0x1a1a1a, 0x5e5e5e, 0xeaeaea, 0xff453a, 0xff9f0a, 0xffd60a, 0x30d158, 0x64d2ff, 0x0a84ff, 0xbf5af2, 0xff375f, 0x0a84ff},
            {0x000000, 0x000000, 0x1a1a1a, 0x5e5e5e, 0xeaeaea, 0xff453a, 0xff9f0a, 0xffd60a, 0x30d158, 0x64d2ff, 0x0a84ff, 0xbf5af2, 0xff375f, 0x0a84ff},
            {.glow = 0.85f}, {.glow = 0.85f}),
        // Aurora: a polar night, green and violet curtains
        glow_skin("aurora", "Aurora",
            {0x07131f, 0x050d16, 0x15324c, 0x6390ad, 0xe2f8ff, 0xff5c8a, 0xffa25f, 0xf0f57a, 0x3dffb0, 0x4ff0ff, 0x6aa8ff, 0xb08fff, 0xff7ad9, 0x3dffb0},
            {0x07131f, 0x050d16, 0x15324c, 0x6390ad, 0xe2f8ff, 0xff5c8a, 0xffa25f, 0xf0f57a, 0x3dffb0, 0x4ff0ff, 0x6aa8ff, 0xb08fff, 0xff7ad9, 0x3dffb0},
            {.glass = 0.62f, .glow = 0.9f, .wash = {0x00805a, 0x06203a, 0x5b23c8}, .wash_alpha = 0.5f},
            {.glass = 0.62f, .glow = 0.9f, .wash = {0x00805a, 0x06203a, 0x5b23c8}, .wash_alpha = 0.5f}),
        // Neon City: rain on a night street, pink signs and a yellow cursor
        glow_skin("neon-city", "Neon City",
            {0x0d0221, 0x0a0118, 0x2a1650, 0x8066b0, 0xf7f2ff, 0xff2a6d, 0xff9e2c, 0xfcee0a, 0x05ffa1, 0x01cdfe, 0x4d7cff, 0xb967ff, 0xff71ce, 0x01cdfe},
            {0x0d0221, 0x0a0118, 0x2a1650, 0x8066b0, 0xf7f2ff, 0xff2a6d, 0xff9e2c, 0xfcee0a, 0x05ffa1, 0x01cdfe, 0x4d7cff, 0xb967ff, 0xff71ce, 0x01cdfe},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0xb0104a, 0x1a0540, 0x0080b0}, .wash_alpha = 0.5f},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0xb0104a, 0x1a0540, 0x0080b0}, .wash_alpha = 0.5f}),
        // Vaporwave: pastel glass by day, a pink-and-cyan night
        glow_skin("vaporwave", "Vaporwave",
            {0xfdf4ff, 0xf6e8ff, 0xead6ff, 0x957bb0, 0x2b1645, 0xe0245e, 0xe8642a, 0xb88600, 0x0f9d77, 0x0592b0, 0x3b6cf2, 0x9b3df0, 0xe23fa8, 0xd946ef},
            {0x1b0f2e, 0x160b26, 0x33205a, 0x8c74b4, 0xf8eaff, 0xff6b9a, 0xffa06b, 0xffe66b, 0x6bffcf, 0x6bf3ff, 0x8ab4ff, 0xd08bff, 0xff8be0, 0xff8be0},
            {.glass = 0.66f, .glow = 0.6f, .wash = {0xff9de2, 0xc4b5fd, 0x8ff5ff}, .wash_alpha = 0.55f},
            {.glass = 0.62f, .glow = 0.95f, .wash = {0xc2188f, 0x2a1250, 0x00a6c8}, .wash_alpha = 0.5f}),
        // Ember: coals in the dark, orange light
        glow_skin("ember", "Ember",
            {0x120604, 0x0c0302, 0x34150b, 0xa06e58, 0xffede2, 0xff4433, 0xff8c1a, 0xffcf3f, 0x9be564, 0x5fd8c9, 0x6fa8ff, 0xe070ff, 0xff6f91, 0xff6a00},
            {0x120604, 0x0c0302, 0x34150b, 0xa06e58, 0xffede2, 0xff4433, 0xff8c1a, 0xffcf3f, 0x9be564, 0x5fd8c9, 0x6fa8ff, 0xe070ff, 0xff6f91, 0xff6a00},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0x7a0e00, 0x140503, 0xc24400}, .wash_alpha = 0.5f},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0x7a0e00, 0x140503, 0xc24400}, .wash_alpha = 0.5f}),
        // Abyss: the deep sea, lit by what lives there
        glow_skin("abyss", "Abyss",
            {0x020b18, 0x010712, 0x0e2e4a, 0x5580a0, 0xd8f4ff, 0xff6b81, 0xffa76b, 0xe6f56b, 0x4dffc3, 0x00e5ff, 0x3d9bff, 0x9d7bff, 0xff7bd0, 0x00e5ff},
            {0x020b18, 0x010712, 0x0e2e4a, 0x5580a0, 0xd8f4ff, 0xff6b81, 0xffa76b, 0xe6f56b, 0x4dffc3, 0x00e5ff, 0x3d9bff, 0x9d7bff, 0xff7bd0, 0x00e5ff},
            {.glass = 0.6f, .glow = 1.0f, .wash = {0x004a75, 0x020b18, 0x00806e}, .wash_alpha = 0.55f},
            {.glass = 0.6f, .glow = 1.0f, .wash = {0x004a75, 0x020b18, 0x00806e}, .wash_alpha = 0.55f}),
        // Toxic: black and acid lime
        glow_skin("toxic", "Toxic",
            {0x060a02, 0x040701, 0x1c2e09, 0x73914c, 0xecffd4, 0xff4d6d, 0xffa63d, 0xf4ff3d, 0xa6ff00, 0x3dffd6, 0x5ab2ff, 0xd17bff, 0xff6bd5, 0xa6ff00},
            {0x060a02, 0x040701, 0x1c2e09, 0x73914c, 0xecffd4, 0xff4d6d, 0xffa63d, 0xf4ff3d, 0xa6ff00, 0x3dffd6, 0x5ab2ff, 0xd17bff, 0xff6bd5, 0xa6ff00},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0x3a6600, 0x060a02, 0x005248}, .wash_alpha = 0.5f},
            {.glass = 0.64f, .glow = 1.0f, .wash = {0x3a6600, 0x060a02, 0x005248}, .wash_alpha = 0.5f}),
        // Holo: iridescent foil, every hue at once
        glow_skin("holo", "Holo",
            {0xfbfaff, 0xf3f0ff, 0xe6e0ff, 0x8a84b0, 0x221d3a, 0xe0306a, 0xe06a20, 0xb08a00, 0x10a070, 0x0894b0, 0x4060f0, 0x8a40e8, 0xd040a8, 0x8a40e8},
            {0x0e0c1a, 0x0a0914, 0x27223f, 0x8a84b0, 0xf4f2ff, 0xff5f8f, 0xffa36b, 0xfff07a, 0x7affc0, 0x7af5ff, 0x8aa8ff, 0xc69bff, 0xff9be6, 0xc69bff},
            {.glass = 0.62f, .glow = 0.55f, .wash = {0xff9be6, 0x9bf5ff, 0xfff09b}, .wash_alpha = 0.6f},
            {.glass = 0.6f, .glow = 0.9f, .wash = {0xa0207a, 0x0a5a7a, 0x8a7a00}, .wash_alpha = 0.5f}),
        // Sakura: frosted pink glass, plum at night
        glow_skin("sakura", "Sakura",
            {0xfff5f8, 0xffeef3, 0xfcdce6, 0xae8696, 0x3d1f2b, 0xd6264f, 0xe0702a, 0xb38600, 0x2f9a62, 0x1593a8, 0x3d6fe0, 0x9c4ddb, 0xe0438f, 0xec4899},
            {0x1f0f17, 0x190b12, 0x3c1e2d, 0x9c7286, 0xffe6f0, 0xff6b8b, 0xffa071, 0xffd97a, 0x7ee0a8, 0x7ad8e6, 0x86a8ff, 0xc99bff, 0xff8cc6, 0xff7eb6},
            {.glass = 0.7f, .glow = 0.45f, .wash = {0xffb3d1, 0xfff0f5, 0xffd2b8}, .wash_alpha = 0.6f},
            {.glass = 0.62f, .glow = 0.85f, .wash = {0x701a48, 0x1f0f17, 0x5a2a20}, .wash_alpha = 0.5f}),
        // Glass: plain frosted glass, white by day and smoke by night
        glow_skin("glass", "Glass",
            {0xf8f9fb, 0xeef0f4, 0xdfe4ec, 0x737d8c, 0x161b24, 0xdc3545, 0xe5702a, 0xb07d00, 0x1f9d6b, 0x0a96b0, 0x1f74e8, 0x7c5ce0, 0xc93d8a, 0x007aff},
            {0x15171c, 0x101216, 0x2a2e37, 0x7a8290, 0xe8ebf0, 0xff6b74, 0xff9f5a, 0xf2cc5c, 0x4fd49a, 0x52d3eb, 0x66b3ff, 0xb39dff, 0xff85c8, 0x0a84ff},
            {.glass = 0.62f, .glow = 0.3f, .wash = {0xffffff, 0xe8eef8, 0xf4f0ff}, .wash_alpha = 0.45f},
            {.glass = 0.58f, .glow = 0.5f, .wash = {0x2a2f3a, 0x08090b, 0x22262e}, .wash_alpha = 0.5f}),
    };
    for (Skin& s : v) unify(s);
    // the two neon editor schemes glow too
    for (Skin& s : v) {
        if (s.id == "synthwave") s.fx_light = s.fx_dark = {.glass = 0.7f, .glow = 1.0f, .wash = {0x8a1a6a, 0x241b2f, 0x1a3a8a}, .wash_alpha = 0.5f};
        if (s.id == "phosphor") s.fx_light = s.fx_dark = {.glow = 0.8f};
    }
    for (Skin& s : v) {
        const auto classic = [](const Chrome& k) { return luma(k.base) < 0.45f ? Palette::dark() : Palette::light(); };
        if (!s.pal_light) s.pal_light = classic(s.light);
        if (!s.pal_dark) s.pal_dark = classic(s.dark);
        make_legible(s.light, *s.pal_light, s.fx_light, s.engine);
        make_legible(s.dark, *s.pal_dark, s.fx_dark, s.engine);
        // green on green: a link was the faintest text of its line
        if (s.id == "phosphor") s.light.accent_ink = s.dark.accent_ink = hex(0x66ffcc);
    }
    return v;
    }();
    return all;
}

/// The theme nexchat starts in: HexChat's own look.
inline constexpr std::string_view default_skin = "clearlooks";

/// The theme called `id`, else the default.
[[nodiscard]] inline const Skin& find_skin(std::string_view id) {
    if (id == "ircpp") id = "frost";   // its name in settings saved before 0.4.5
    const Skin* other = &skins().front();
    for (const Skin& s : skins()) {
        if (s.id == id) return s;
        if (s.id == default_skin) other = &s;
    }
    return *other;
}

}  // namespace nx::kit::ui
