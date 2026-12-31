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
//     a few metrics. Most new themes are just a new row in themes.cpp — a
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
#include <cstdint>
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

/// A picture behind the glass (scene.hpp).
enum class Scene : std::uint8_t {
    none, stars, sunset, rain, scanlines, petals, snow, bubbles, skyline, blueprint, circuit, waves, mountains, curtains,
    confetti, halftone, embers, hearts, stripes, rays, beams, contours, planet, arcade
};

/// The glass and the neon of a theme, per mode.
struct Fx {
    float glass = 1.0f;     ///< the panes' opacity; below 1 the window sees through (macOS) and the wash shows
    float glow  = 0.0f;     ///< 0..1: focus, selection, badges and accents shine in their colour
    std::array<std::uint32_t, 3> wash{};   ///< the window behind the panes: the middle colour, lit by the others from two corners (all 0: the panel colour)
    float wash_alpha = 1.0f;
    float blur  = 28.0f;    ///< how far the desktop behind is blurred (points)
    Scene scene = Scene::none;              ///< drawn on the wash, seen through the panes
    std::array<std::uint32_t, 2> ink{};     ///< its colours
    float scene_alpha = 0.5f;
    [[nodiscard]] bool has_wash() const { return wash[0] != 0 || wash[1] != 0 || wash[2] != 0; }
    [[nodiscard]] float corner_alpha() const { return std::min(wash_alpha * 1.3f, 1.0f); }   ///< the corner lights, at their source
    [[nodiscard]] bool see_through() const { return glass < 1.0f; }
    /// What can be behind the panes, each as strong as it gets there.
    [[nodiscard]] std::vector<Rgb> behind() const {
        std::vector<Rgb> v;
        for (const std::uint32_t c : wash) v.push_back(hex(c).with_alpha(corner_alpha()));
        if (scene != Scene::none) for (const std::uint32_t c : ink) v.push_back(hex(c).with_alpha(std::min(scene_alpha * 1.4f, 1.0f)));
        return v;
    }
    friend bool operator==(const Fx&, const Fx&) = default;
};

/// The shelves of the Theme page, in its order.
inline constexpr std::array<std::string_view, 9> theme_kinds{"Scenes", "Neon", "Modern", "Editor", "Retro", "Nature", "Candy", "Loud", "Classic"};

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
    bool neon = false;          ///< one of the glass-and-neon themes
    std::string_view kind{};    ///< its shelf in Preferences: one of theme_kinds
    std::string_view about{};   ///< a few words on it; the search reads them too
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
        for (const Rgb c : fx.behind()) on.push_back(mayag::mix(k.bg, c.with_alpha(1.0f), (1.0f - fx.glass) * c.a));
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
        for (const Rgb c : fx.behind()) chat.push_back(mayag::mix(p.bg(), c.with_alpha(1.0f), (1.0f - fx.glass) * c.a));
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

/// Every theme there is (themes.cpp).
[[nodiscard]] std::span<const Skin> skins();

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
