// SPDX-License-Identifier: MIT
// pickers.cpp: what opens over a window to choose something: a dropdown (with
// a search, and each name in its own typeface, it's the font picker) and the
// colour picker. One at a time.

#include "tools.hpp"

#include <map>

#include "fonts.hpp"
#include "pickers.hpp"

#include "lists.h"

#include <cstdio>
#include <cstdlib>

namespace nx::gui {

using namespace mayag;

namespace {

constexpr int drop_rows = 12;
float drop_row = 26;            // a row's height, as last drawn

struct ColorEdit {
    std::uint64_t window = 0;
    int slot = 0;
    std::string title;
    Okhsv v{};
    Rgb was{};
    std::string hex;
    std::vector<float> xs;
    Vec2 at{};
};
std::optional<ColorEdit>& color() { static std::optional<ColorEdit> c; return c; }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::vector<int> shown(const Drop& d) {
    std::vector<int> v;
    const std::string q = lower(d.query);
    for (std::size_t i = 0; i < d.choices.size(); ++i) if (q.empty() || lower(d.choices[i]).find(q) != std::string::npos) v.push_back(static_cast<int>(i));
    return v;
}
void reveal(Drop& d) {
    const float row = drop_row, y = static_cast<float>(d.hover) * row, high = drop_rows * row;
    float& at = d.scroll.offset.y;
    at = std::max(0.0f, std::clamp(at, y + row - high, y));
}
void drop_close() {
    drop().reset();
    if (entry_state().id == "drop-find") entry_state() = {};
}
void drop_pick(int i) {
    const auto pick = std::move(drop()->pick);
    drop_close();
    if (i >= 0 && pick) pick(i);
}

int packed(Rgb c) {
    const auto b = [](float x) { return std::clamp(static_cast<int>(x * 255.0f + 0.5f), 0, 255); };
    return b(c.c0) << 16 | b(c.c1) << 8 | b(c.c2);
}
std::string hex_of(int rgb) {
    char s[8];
    std::snprintf(s, sizeof s, "#%06x", static_cast<unsigned>(rgb));
    return s;
}
/// "#rrggbb", "rrggbb" or "#rgb"; -1: not a colour.
int parse_hex(std::string t) {
    if (t.starts_with('#')) t.erase(0, 1);
    if (t.size() == 3) t = {t[0], t[0], t[1], t[1], t[2], t[2]};
    if (t.size() != 6) return -1;
    char* end = nullptr;
    const long v = std::strtol(t.c_str(), &end, 16);
    return *end == 0 && t[0] != '-' && t[0] != '+' ? static_cast<int>(v) : -1;
}
void show_color(Okhsv v) {
    color()->v = v;
    color_preview() = {color()->slot, packed(okhsv_to_srgb(v))};
    if (entry_state().id != "col-hex") color()->hex = hex_of(color_preview()->second);
}
void color_close(bool keep) {
    if (!color()) return;
    const auto p = std::exchange(color_preview(), std::nullopt);
    if (keep && p) nx_color_set(p->first, p->second);
    color().reset();
    if (entry_state().id == "col-hex") entry_state() = {};
}

}  // namespace

std::optional<std::pair<int, int>>& color_preview() { static std::optional<std::pair<int, int>> p; return p; }

Vec2 anchor_of(const ToolClick& c) { return child_pointer() - c.local; }

void open_drop(std::uint64_t window, Vec2 at, float width, std::vector<std::string> choices, std::string chosen, std::function<void(int)> pick) {
    pickers_close(window);
    Drop d;
    d.window = window;
    d.choices = std::move(choices);
    d.chosen = std::move(chosen);
    d.at = at;
    d.width = width;
    d.pick = std::move(pick);
    for (std::size_t i = 0; i < d.choices.size(); ++i) if (d.choices[i] == d.chosen) d.hover = static_cast<int>(i);
    if (d.hover >= drop_rows) d.scroll.offset.y = static_cast<float>(d.hover - 3) * drop_row;
    drop() = std::move(d);
}

void open_font_picker(std::uint64_t window, Vec2 at, float width, std::vector<std::string> families, std::string chosen, std::function<void(int)> pick) {
    // each name in its own face, as many as mayag has room for. There are two
    // lists (the chat's, the window's): the roles are dealt again when the
    // other one opens, from faces read once
    static std::vector<FontFamily> faces;
    static std::vector<std::string> shown;
    static std::map<std::string, typo::system::LoadedFamily> read;
    if (shown != families) {
        faces.clear();
        typo::FontStack& stack = *nx::kit::app::app_fonts();
        for (std::size_t i = 0; i < families.size() && i < custom_family_count; ++i) {
            auto it = read.find(families[i]);
            if (it == read.end()) it = read.emplace(families[i], typo::system::load_family(families[i], false)).first;
            if (typo::system::attach_loaded(stack, custom_family(i), it->second)) faces.push_back(custom_family(i));
            else { stack.unset_family(custom_family(i)); faces.push_back(FontFamily::ui); }
        }
        shown = families;
    }
    open_drop(window, at, width, std::move(families), std::move(chosen), std::move(pick));
    drop()->fonts = faces;
    drop()->search = true;
    entry_focus("drop-find", 0);
}

void open_color_picker(std::uint64_t window, Vec2 at, int slot, std::string title, Rgb now) {
    pickers_close(window);
    ColorEdit e;
    e.window = window;
    e.slot = slot;
    e.title = std::move(title);
    e.was = now;
    e.v = srgb_to_okhsv(now);
    e.hex = hex_of(packed(now));
    e.at = at;
    color() = std::move(e);
}

void pickers_close(std::uint64_t window) {
    if (drop() && drop()->window == window) drop_close();
    if (color() && color()->window == window) color_close(true);
}
bool picker_open(std::uint64_t window) { return (drop() && drop()->window == window) || (color() && color()->window == window); }

Node with_pickers(const Ui& u, std::uint64_t window, Node body) {
    if (drop() && drop()->window == window) {
        Drop& d = *drop();
        const std::vector<int> v = shown(d);
        const float row = drop_row = choice_row(u), high = static_cast<float>(std::clamp(static_cast<int>(v.size()), 1, drop_rows)) * row + 12 + (d.search ? u.L.skin->control_h + 8 : 0.0f);
        const float below = d.at.y + u.L.skin->control_h + 3;
        // under its button; over it when there's more room there
        float y = below + high > u.c.size.y - 4 && d.at.y > u.c.size.y - below ? d.at.y - high - 3 : below;
        y = std::clamp(y, 4.0f, std::max(4.0f, u.c.size.y - high - 4));
        const float x = std::clamp(d.at.x, 4.0f, std::max(4.0f, u.c.size.x - d.width - 4));
        std::optional<Node> top;
        if (d.search) {
            EntryOpts o = entry_opts("drop-find", 0, &d.xs);
            o.placeholder = "Search";
            top = search_field(u, "drop-find", d.query, std::move(o));
        }
        Node list = choice_list(u, "drop", {d.choices, v, d.chosen, d.hover, d.fonts.empty() ? nullptr : &d.fonts, &d.scroll}, d.width, drop_rows, std::move(top));
        return (z(node(std::move(body)), node(std::move(list)) | absolute(x, y)) | fill_both()).build();
    }
    if (color() && color()->window == window) {
        ColorEdit& e = *color();
        const Palette& pal = u.L.pal;
        const Rgb now = okhsv_to_srgb(e.v);
        const bool ground = e.slot == COL_BG || e.slot == COL_MARK_BG;
        ColorPanel p{.title = e.title, .v = e.v, .was = e.was, .hex = e.hex, .hex_opts = entry_opts("col-hex", 0, &e.xs)};
        p.text = ground ? (e.slot == COL_BG ? pal.fg() : pal.mark_fg()) : now;
        p.ground = ground ? now : e.slot == COL_MARK_FG ? pal.mark_bg() : pal.bg();
        p.themes = color_preview() ? color_preview()->second < 0 : nx_color_get(e.slot) < 0;
        const Vec2 s = color_panel_size;
        const float x = std::clamp(e.at.x - s.x + 40, 4.0f, std::max(4.0f, u.c.size.x - s.x - 4));
        const float y = std::clamp(e.at.y + 28, 4.0f, std::max(4.0f, u.c.size.y - s.y - 4));
        return (z(node(std::move(body)), node(color_panel(u, "col", p)) | absolute(x, y)) | fill_both()).build();
    }
    return body;
}

bool pickers_click(const ToolClick& c) {
    if (drop()) {
        if (c.node == node_id("drop-find") || c.node == node_id("drop-panel") || c.node == node_id("drop-area")) return true;
        drop_pick(which(c.node, "drop", drop()->choices.size()));       // elsewhere: closed
        return true;
    }
    if (!color()) return false;
    if (c.node == node_id("col-area") || c.node == node_id("col-hue") || c.node == node_id("col-hex") || c.node == node_id("col-panel")) return true;
    if (const int i = which(c.node, "col-pick", 16); i >= 0) {
        entry_state() = {};
        show_color(srgb_to_okhsv(look_palette()[i], color()->v.h));
        return true;
    }
    if (const int b = which(c.node, "col-btn", 3); b >= 0) {
        if (b == 0) {
            entry_state() = {};
            color_preview() = {color()->slot, -1};
            color()->v = srgb_to_okhsv(look_palette()[color()->slot], color()->v.h);
            color()->hex = hex_of(packed(okhsv_to_srgb(color()->v)));
        } else color_close(b == 2);
        return true;
    }
    color_close(true);
    return true;
}

bool pickers_slide(std::uint64_t node, Vec2 local) {
    if (!color()) return false;
    Okhsv v = color()->v;
    if (node == node_id("col-area")) {
        v.s = std::clamp(local.x / color_area_size.x, 0.0f, 1.0f);
        v.v = std::clamp(1 - local.y / color_area_size.y, 0.0f, 1.0f);
    } else if (node == node_id("col-hue")) {
        v.h = std::min(fraction_at(local.x, color_area_size.x, hue_knob) * 360.0f, 359.9f);
        // on a grey a hue shows nothing: give it some colour to be seen by
        if (v.s < 0.02f) v.s = 0.6f;
        if (v.v < 0.05f) v.v = 0.7f;
    } else return false;
    entry_state() = {};
    show_color(v);
    return true;
}

bool pickers_key(std::uint64_t window, Key k) {
    if (color() && color()->window == window) {
        if (k != Key::escape && k != Key::enter) return false;
        color_close(k == Key::enter);
        return true;
    }
    if (!drop() || drop()->window != window) return false;
    Drop& d = *drop();
    const std::vector<int> v = shown(d);
    const int n = static_cast<int>(v.size());
    switch (k) {
        case Key::escape: drop_close(); return true;
        case Key::enter: drop_pick(d.hover >= 0 && d.hover < n ? v[static_cast<std::size_t>(d.hover)] : -1); return true;
        case Key::up: case Key::down: case Key::page_up: case Key::page_down: {
            const int by = k == Key::up ? -1 : k == Key::down ? 1 : k == Key::page_up ? -drop_rows : drop_rows;
            if (n > 0) { d.hover = std::clamp(d.hover + by, 0, n - 1); reveal(d); }
            return true;
        }
        default: return !d.search;      // with a search the rest is typed there
    }
}

bool pickers_type(std::uint64_t window, std::string_view text) {
    if (!drop() || drop()->window != window || drop()->search || text.empty()) return false;
    // a letter goes to the next name that starts with it
    Drop& d = *drop();
    const int n = static_cast<int>(d.choices.size());
    for (int i = 1; i <= n; ++i) {
        const int at = (std::max(d.hover, 0) + i) % n;
        if (lower(d.choices[static_cast<std::size_t>(at)]).starts_with(lower(std::string{text}))) { d.hover = at; reveal(d); break; }
    }
    return true;
}

ScrollState* pickers_scroll(std::uint64_t node) {
    if (!drop()) return nullptr;
    return node == node_id("drop-area") || which(node, "drop", drop()->choices.size()) >= 0 ? &drop()->scroll : nullptr;
}

std::string* pickers_entry_text(std::string_view id) {
    if (id == "drop-find" && drop()) return &drop()->query;
    if (id == "col-hex" && color()) return &color()->hex;
    return nullptr;
}
std::vector<float>* pickers_entry_xs(std::string_view id) {
    if (id == "drop-find" && drop()) return &drop()->xs;
    if (id == "col-hex" && color()) return &color()->xs;
    return nullptr;
}
void pickers_entry_changed(std::string_view id) {
    if (id == "drop-find" && drop()) { drop()->hover = 0; drop()->scroll.offset.y = 0; }
    if (id == "col-hex" && color())
        if (const int rgb = parse_hex(color()->hex); rgb >= 0) {
            color()->v = srgb_to_okhsv(hex(static_cast<std::uint32_t>(rgb)), color()->v.h);
            color_preview() = {color()->slot, rgb};
        }
}

}  // namespace nx::gui
