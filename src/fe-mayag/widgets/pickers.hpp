// SPDX-License-Identifier: MIT
#pragma once
// pickers.hpp: the controls of Preferences and the dialogs that choose something
//
//   card, card_row      a titled group of rows: a label, its help, a control
//   segmented           two or three choices side by side
//   number_field        an entry with - and + in it
//   slider              a track and a knob; fraction_at turns a press into 0..1
//   search_field        an entry with a magnifier
//   choice_list         what a dropdown opens: rows, each in its own font if it has one
//   theme_card          a theme as a small picture of the window
//   color_panel         saturation by value, hue, hex, contrast
//   empty_state         what a list says when there's nothing in it
//   alert_dialog        a message or a question, prompt_dialog one with an entry
//
// As everywhere in the kit they draw what they're given and name their nodes;
// the program decides what a click or a drag on one means.

#include "controls.hpp"
#include "logo.hpp"
#include "scene.hpp"

#include <mayag/widget/color_picker.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace nx::kit::ui {

[[nodiscard]] inline float small_font(const Ui& u) { return std::round(u.L.ui_size * 0.87f); }
/// Secondary text: the text colour let down to `a`, but never past reading
/// on a card or on the window.
[[nodiscard]] inline Rgb quiet(const Ui& u, float a = 0.58f) {
    const Look& L = u.L;
    const Rgb bg_ = L.solid_bg.a > 0.0f ? L.solid_bg : L.ui.bg;
    const std::array<Rgb, 2> on{bg_, mix(bg_, colors::white, L.dark ? 0.055f : 0.8f)};
    const auto least = [&](float t) { return std::min(contrast_ratio(mix(on[0], L.ui.fg, t), on[0]), contrast_ratio(mix(on[1], L.ui.fg, t), on[1])); };
    while (a < 1.0f && least(a) < ink_contrast) a += 0.04f;
    return L.ui.fg.fade(std::min(a, 1.0f));
}
[[nodiscard]] inline auto small_text(const Ui& u, std::string_view s) {
    return text_owned(std::string{s}) | font(small_font(u)) | fg(quiet(u)) | wrap_text;
}

// ── cards ───────────────────────────────────────────────────────────────

[[nodiscard]] inline Node card(const Ui& u, std::vector<Node> rows) {
    const Look& L = u.L;
    std::vector<Node> in;
    const Rgb rule = L.modern() ? paint::hair(L, 0.08f) : contrast_ratio(L.ui.borders, L.ui.base) < 1.8f ? paint::hair(L, 0.12f) : L.ui.borders.fade(0.45f);
    for (Node& r : rows) {
        if (!in.empty()) in.push_back((h(node(hline(rule)) | grow()) | pad(0, 0, 0, 12) | fill_width()).build());
        in.push_back(std::move(r));
    }
    return (v_list(std::move(in)) | fill_width() | radius(L.modern() ? L.r(8) : L.skin->radius + 1) | bg(L.gtk2() ? L.ui.base : paint::raised(L))
            | border(1, L.modern() ? paint::hair(L, 0.1f) : L.ui.borders) | clip).build();
}
[[nodiscard]] inline Node card_title(const Ui& u, std::string_view s, bool first = false) {
    // the classic themes head a section as HexChat does, in bold
    if (!u.L.modern()) return (h(text_owned(std::string{s}) | font(u.L.ui_size) | bold | fg(u.L.ui.fg)) | pad(first ? 0.0f : 10.0f, 0, 0, 0)).build();
    return (h(text_owned(std::string{s}) | font(small_font(u)) | bold | fg(quiet(u, 0.62f))) | pad(first ? 2.0f : 12.0f, 0, 0, 2)).build();
}

/// A row of a card: a title, its help, the control. The words get the width
/// the control leaves (Ui::card_w says of what), and wrap there; with too
/// little left the control goes under them. `id`: the whole row can be
/// clicked (a switch's).
[[nodiscard]] inline Node card_row(const Ui& u, std::string_view title, std::string_view help, Node control,
                                   std::string_view id = {}, std::size_t i = no_index) {
    constexpr float side = 12, between = 16, least = 150;
    // one sentence needs no full stop; some of HexChat's have one
    if (help.ends_with('.') && !help.ends_with("..") && help.find(". ") == std::string_view::npos) help.remove_suffix(1);
    std::vector<Node> said;
    said.push_back(Node(label_c(u, title, u.L.ui.fg) | wrap_text));
    if (!help.empty()) said.push_back(Node(small_text(u, help)));
    Node words = v_list(std::move(said), 2).build();
    const bool hot = !id.empty() && u.hovered(detail::nid(id, i));
    const Rgb face = u.L.ui.fg.fade(hot ? 0.035f : 0.0f);
    const float inner = u.card_w - 2 * side, room = inner - between - u.width_of(control);
    Node n;
    if (u.card_w > 0 && room < std::min(least, u.width_of(words))) {
        words.style().layout.width = px(inner);
        control.style().layout.max_width = px(inner);
        n = (v(node(std::move(words)), node(std::move(control))) | gap(7) | align(Align::start) | pad(9, side) | fill_width() | bg(face)).build();
    } else {
        // a width, not a flex factor: a row is as tall as its words are before they're squeezed
        if (u.card_w > 0) { words.style().layout.width = px(room); words.style().layout.grow = 1; }
        else { words.style().layout.grow = words.style().layout.shrink = 1; words.style().layout.min_width = px(0); }
        n = (h(node(std::move(words)), node(std::move(control))) | gap(between) | align(Align::center) | pad(7, side) | min_size(0, 40) | fill_width()
             | bg(face)).build();
    }
    if (!id.empty()) { n.style().id = detail::nid(id, i); n.style().cursor = CursorShape::arrow; }
    return n;
}

// ── forms ───────────────────────────────────────────────────────────────
//
// Settings. The modern themes draw them as cards; the classic ones as
// HexChat's dialogs: a column of labels with their fields beside them, check
// boxes before their words, on the window's own colour.

inline constexpr float form_indent = 12;

[[nodiscard]] inline Node form_box(const Ui& u, std::vector<Node> rows) {
    if (u.L.modern()) return card(u, std::move(rows));
    return (v_list(std::move(rows), 5) | pad(0, 0, 0, form_indent) | fill_width()).build();
}

/// A field and its label. `fill`: in a classic form the field takes the rest of the row.
[[nodiscard]] inline Node form_row(const Ui& u, std::string_view title, std::string_view help, Node control, bool fill = false) {
    if (u.L.modern()) return card_row(u, title, help, std::move(control));
    constexpr float between = 10;
    const float all = std::max(u.card_w - form_indent, 120.0f), room = all - u.label_w - between;
    std::string says{title};
    if (!says.empty() && !says.ends_with(':') && !says.ends_with('?')) says += ':';
    Node label = Node(label_c(u, says, u.L.ui.fg) | wrap_text);
    const bool beside = u.width_of(control) <= room || fill;
    label.style().layout.width = px(beside ? u.label_w : all);
    if (fill) control.style().layout.width = px(room);
    else control.style().layout.max_width = px(beside ? room : all);
    std::vector<Node> v;
    if (beside) v.push_back((h(node(std::move(label)), node(std::move(control))) | gap(between) | align(Align::center) | fill_width()).build());
    else { v.push_back(std::move(label)); v.push_back(std::move(control)); }
    if (!help.empty()) {
        Node about = Node(small_text(u, help));
        about.style().layout.width = px(beside ? room : all);
        v.push_back((h(node(std::move(about))) | pad(0, 0, 2, beside ? u.label_w + between : 0.0f)).build());
    }
    return (v_list(std::move(v), 3) | align(Align::start) | fill_width()).build();
}

/// Something to turn on or off: id_of(id, i). `row`: the row's own id, when
/// the program tells the two apart.
[[nodiscard]] inline Node check_row(const Ui& u, std::string_view title, std::string_view help, std::string_view id, bool on,
                                    bool sensitive = true, std::size_t i = no_index, std::string_view row = {}) {
    if (u.L.modern()) return card_row(u, title, help, switch_(u, id, on, sensitive, i), row, i);
    const auto rid = detail::nid(row.empty() ? id : row, i), bid = detail::nid(id, i);
    const float all = std::max(u.card_w - form_indent, 120.0f), words = all - 22;
    Node box_ = check_box(u, on, sensitive && (u.hovered(rid) || u.hovered(bid)), sensitive, false);
    if (!row.empty() && sensitive) box_ = [&] { Node n = h(node(std::move(box_))).build(); n.style().id = bid; return n; }();
    Node label = Node(label_c(u, title, sensitive ? u.L.ui.fg : u.L.ui.dim) | wrap_text);
    label.style().layout.max_width = px(words);
    std::vector<Node> v;
    v.push_back((h(node(std::move(box_)), node(std::move(label))) | gap(7) | align(Align::center) | pad(2, 0)).build());
    if (help.ends_with('.') && !help.ends_with("..") && help.find(". ") == std::string_view::npos) help.remove_suffix(1);
    if (!help.empty()) {
        Node about = Node(small_text(u, help));
        about.style().layout.width = px(words);
        v.push_back((h(node(std::move(about))) | pad(0, 0, 2, 20)).build());
    }
    Node n = (v_list(std::move(v)) | align(Align::start)).build();
    if (sensitive) { n.style().id = rid; n.style().cursor = CursorShape::arrow; }
    return n;
}

/// Small text with a control at its right, between cards: it wraps in what
/// the control leaves.
[[nodiscard]] inline Node note_row(const Ui& u, std::string_view says, Node control) {
    constexpr float between = 12;
    Node words = Node(small_text(u, says));
    words.style().layout.width = px(std::max(u.card_w - 4 - between - u.width_of(control), 100.0f));
    words.style().layout.grow = 1;
    return (h(node(std::move(words)), node(std::move(control))) | gap(between) | align(Align::center) | pad(0, 2) | fill_width()).build();
}

// ── small controls ──────────────────────────────────────────────────────

/// Choices side by side, the chosen one raised. Segments: id_of(id, first + i).
[[nodiscard]] inline Node segmented(const Ui& u, std::string_view id, const std::vector<std::string>& choices, int chosen, std::size_t first = 0) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const float hh = L.skin->control_h;
    std::vector<Node> v;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const bool on = static_cast<int>(i) == chosen, hot = u.hov(id, first + i);
        Node s = (h(text_owned(choices[i]) | font(L.ui_size) | fg(on ? k.selected_fg : k.fg.fade(hot ? 1.0f : 0.75f))) | center | pad(0, 12)
                  | height(hh - 4) | radius(L.modern() ? L.r(5) : L.skin->radius) | bg(on ? k.selected_bg : paint::hair(L, hot ? 0.08f : 0.0f))).build();
        s.style().id = node_id(id, first + i);
        s.style().cursor = CursorShape::arrow;
        v.push_back(std::move(s));
    }
    return (h_list(std::move(v), 2) | align(Align::center) | pad(2) | radius(L.modern() ? L.r(7) : L.skin->radius + 1) | bg(L.modern() ? paint::hair(L, 0.05f) : k.fg.fade(0.06f))
            | border(1, L.modern() ? paint::hair(L, 0.1f) : k.borders)).build();
}

/// A number: typed, or stepped with spin_arrow(id, up, i).
[[nodiscard]] inline Node number_field(const Ui& u, std::string_view id, std::string_view value, std::string_view unit, EntryOpts o, std::size_t i,
                                       float width_px = 118) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const float hh = L.skin->control_h;
    const bool focus = o.focused;
    o.bare = true;
    if (L.gtk2()) {
        // GTK2's spin button: the field, and two small arrows stacked at its end
        const auto arrow = [&](char dir, bool up) {
            const auto sid = spin_arrow(id, up, i);
            Node b = paint::button(L, (h(node(paint::arrow(L, dir, k.fg, 9))) | center | size(17, hh / 2)).build(),
                                   paint::state_of(true, u.hovered(sid), u.pressed(sid)));
            b.style().id = sid;
            b.style().cursor = CursorShape::arrow;
            return b;
        };
        Node typed = paint::field(L, (h(node(entry(u, id, value, std::move(o), i)) | grow(1, 1) | min_size(0, 0)) | align(Align::center) | height(hh)
                                      | width(width_px - 40) | clip).build(), k.base, focus, true);
        Node spin = (h(node(std::move(typed)), v(node(arrow('u', true)), node(arrow('d', false)))) | align(Align::center)).build();
        if (unit.empty()) return spin;
        return (h(node(std::move(spin)), text_owned(std::string{unit}) | font(L.ui_size) | fg(k.fg)) | gap(7) | align(Align::center)).build();
    }
    const auto step = [&](const char* g, bool up) {
        const auto sid = spin_arrow(id, up, i);
        Node b = (h(text_owned(std::string{g}) | glyph_size(13) | fg(k.text.fade(0.8f))) | center | size(24, hh - 2)
                  | bg(k.text.fade(u.pressed(sid) ? 0.14f : u.hovered(sid) ? 0.08f : 0.0f))).build();
        b.style().id = sid;
        b.style().cursor = CursorShape::arrow;
        return b;
    };
    Node f = paint::field(L, (h(node(entry(u, id, value, std::move(o), i)) | grow(1, 1) | min_size(0, 0), node(step("\u2212", false)), node(step("+", true)))
                              | align(Align::center) | height(hh) | width(width_px) | clip).build(), k.base, focus, true);
    if (unit.empty()) return f;
    return (h(node(std::move(f)), text_owned(std::string{unit}) | font(L.ui_size) | fg(quiet(u))) | gap(7) | align(Align::center)).build();
}

inline constexpr float slider_knob = 16;
/// `at` 0..1. The track is id_of(id); fraction_at() reads a press on it.
[[nodiscard]] inline Node slider(const Ui& u, std::string_view id, float at, float w) {
    const Chrome& k = u.L.ui;
    const bool hot = u.hov(id) || u.prs(id);
    at = std::clamp(at, 0.0f, 1.0f);
    const float x = at * (w - slider_knob), mid = slider_knob / 2;
    Node n = (z(box() | size(w, 4) | radius(2) | bg(k.fg.fade(u.L.dark ? 0.12f : 0.2f)) | absolute(0, mid - 2 + 3),
                box() | size(x + mid, 4) | radius(2) | bg(k.selected_bg) | absolute(0, mid - 2 + 3),
                box() | size(slider_knob, slider_knob) | radius(u.L.modern() ? u.L.r(mid) : mid) | bg(colors::white) | border(1, colors::black.fade(0.18f))
                    | shadow(hot ? 5.0f : 3.0f, colors::black.fade(0.3f), {0, 1}) | absolute(x, 3))
              | size(w, slider_knob + 6)).build();
    n.style().id = node_id(id);
    n.style().cursor = CursorShape::arrow;
    return n;
}
[[nodiscard]] inline float fraction_at(float x, float w, float knob = slider_knob) { return std::clamp((x - knob / 2) / (w - knob), 0.0f, 1.0f); }

/// The magnifier: a ring and a handle.
[[nodiscard]] inline Node magnifier(Rgb c) {
    return (z(box() | size(9, 9) | radius(4.5f) | border(1.5f, c) | absolute(0, 0),
              box() | size(2, 2) | radius(1) | bg(c) | absolute(8, 8), box() | size(2, 2) | radius(1) | bg(c) | absolute(9.5f, 9.5f)) | size(12, 12)).build();
}
[[nodiscard]] inline Node search_field(const Ui& u, std::string_view id, std::string_view value, EntryOpts o) {
    const Look& L = u.L;
    const bool focus = o.focused;
    o.bare = true;
    return paint::field(L, (h(node(magnifier(L.ui.text.fade(0.5f))), node(entry(u, id, value, std::move(o))) | grow(1, 1) | min_size(0, 0))
                            | align(Align::center) | pad(0, 2, 0, 9) | height(L.skin->control_h) | fill_width() | clip).build(), L.ui.base, focus, true);
}

[[nodiscard]] inline Node empty_state(const Ui& u, std::string_view title, std::string_view hint) {
    return (v(text_owned(std::string{title}) | font(u.L.ui_size + 2) | bold | fg(quiet(u, 0.7f)),
              h(small_text(u, hint) | text_center) | max_size(380, 200))
            | gap(5) | align(Align::center) | justify(Justify::center) | pad(20) | fill_both()).build();
}

// ── a dropdown's list ───────────────────────────────────────────────────

struct Choices {
    const std::vector<std::string>& names;
    const std::vector<int>& shown;              ///< which of them, in order (what the search left)
    std::string_view chosen;
    int hover = -1;                             ///< an index into `shown`: where the keys are
    const std::vector<FontFamily>* fonts = nullptr;     ///< a name's own typeface
    const ScrollState* scroll = nullptr;
};
[[nodiscard]] inline float choice_row(const Ui& u) { return std::round(u.L.ui_size * 1.25f) + 10; }

/// Rows: id_of(id, index into names). `top`: a search field over them.
[[nodiscard]] inline Node choice_list(const Ui& u, std::string_view id, const Choices& c, float w, int rows, std::optional<Node> top = {}) {
    const Look& L = u.L;
    const Chrome& k = L.ui;
    const float rh = choice_row(u);
    const int n = static_cast<int>(c.shown.size());
    const auto row = [&](int r) {
        const auto i = static_cast<std::size_t>(c.shown[static_cast<std::size_t>(r)]);
        const bool hot = r == c.hover || u.hov(id, i), on = c.names[i] == c.chosen;
        const Rgb ink = hot ? k.selected_fg : k.fg;
        Node name = Node(text_owned(c.names[i]) | font(L.ui_size) | fg(ink));
        if (c.fonts != nullptr && i < c.fonts->size()) name = Node(text_owned(c.names[i]) | font(L.ui_size) | fg(ink) | family((*c.fonts)[i]));
        Node mark = on ? tick(hot ? ink : k.accent_ink, 12) : gap_box(0, 0);
        Node x = (h(h(node(std::move(mark))) | center | width(18), node(std::move(name)) | grow(1, 1) | min_size(0, 0))
                  | gap(4) | align(Align::center) | pad(0, 8, 0, 6) | height(rh) | fill_width() | clip).build();
        x = paint::menu_item(L, std::move(x), hot);
        x.style().id = node_id(id, i);
        x.style().cursor = CursorShape::arrow;
        return x;
    };
    std::vector<Node> v;
    if (top) v.push_back((node(std::move(*top)) | pad(2, 2, 6, 2) | fill_width()).build());
    if (n == 0) v.push_back((h(small_text(u, "Nothing by that name")) | center | height(rh) | fill_width()).build());
    else if (c.scroll != nullptr && n > rows) {
        const float hh = static_cast<float>(rows) * rh;
        Node area = (virtual_list(within_rows(*c.scroll, n, rh), n, rh, row) | scroll(*c.scroll) | height(hh) | fill_width() | clip).build();
        area.style().id = node_id(std::string{id} + "-area");
        v.push_back((z(node(std::move(area)), node(vscroll_indicator(u, *c.scroll, k.fg, {}))) | height(hh) | fill_width()).build());
    } else for (int r = 0; r < n; ++r) v.push_back(row(r));
    Node box_ = paint::menu_box(L, (v_list(std::move(v)) | pad(L.modern() ? 5.0f : 2.0f) | width(w)).build());
    box_.style().id = node_id(std::string{id} + "-panel");
    return box_;
}

// ── themes ──────────────────────────────────────────────────────────────

/// How tall a theme's picture is, and the whole card with its name.
inline constexpr float theme_pic_h = 106, theme_card_h = theme_pic_h + 6 + 17;

/// A theme as a small picture of the window: its panes over its own backdrop,
/// a talk in its nick colours, a mention, the tab you're in.
[[nodiscard]] inline Node theme_card(const Ui& u, const Skin& s, bool dark, bool on, std::size_t i, float w) {
    const Look T = Look::of(s.id, dark);
    const Chrome& k = u.L.ui;
    const auto bar = [](float w, Rgb c, float hh = 3) { return (box() | size(w, hh) | radius(hh / 2) | bg(c)).build(); };
    const auto line = [&](int nick, float nw, float w, Rgb ink) {
        return (h(h(spacer(), node(bar(nw, T.pal[nick]))) | width(18), node(bar(w, ink))) | gap(4) | align(Align::center) | height(5)).build();
    };
    const Rgb said = T.pal.fg().fade(0.62f);
    const Rgb side = T.list_bg(), rule = T.modern() ? paint::hair(T, 0.12f) : T.ui.borders;
    Node tree = (v(node(bar(18, T.list_fg().fade(0.45f))),
                   h(node(bar(20, T.list_sel_fg()))) | align(Align::center) | pad(0, 4) | height(9) | radius(T.r(2)) | bg(T.list_sel_bg()) | margin(0, -4, 0, -4),
                   node(bar(22, T.list_fg().fade(0.6f))), node(bar(14, T.pal[COL_NEW_MSG])), node(bar(19, T.pal[COL_HILIGHT])))
                 | gap(5) | pad(7, 7) | width(40) | bg(side)).build();
    // a mention is on a tint of its colour, a link in the accent
    Node mention = (h(node(line(20, 16, 30, T.pal[COL_HILIGHT]))) | align(Align::center) | height(9) | margin(-2, -6, -2, -6) | pad(0, 6) | bg(T.pal[COL_HILIGHT].fade(0.08f))).build();
    Node chat = (v(node(line(19, 12, 46, said)), node(std::move(mention)), node(line(22, 10, 52, said)), node(line(24, 14, 28, T.ui.accent_ink)),
                   node(line(26, 12, 40, said)), node(line(18, 15, 34, said)), node(line(28, 11, 48, said)))
                 | gap(4) | pad(7, 6) | grow(1, 1) | min_size(0, 0) | bg(T.pal.bg()) | clip).build();
    std::vector<Node> who;
    for (const int c : {20, 27, 23, 29, 21}) who.push_back((h(node(bar(3, T.pal[c])), node(bar(c % 2 ? 12.0f : 9.0f, T.list_fg().fade(0.55f)))) | gap(3) | align(Align::center) | height(3)).build());
    Node people = (v_list(std::move(who), 5) | pad(7, 5) | width(28) | bg(side)).build();
    Node input = (h(node(bar(14, T.ui.fg.fade(0.7f))), node(bar(1.5f, T.ui.accent_ink, 7))) | gap(6) | align(Align::center) | pad(0, 7) | height(14) | bg(T.pal.bg())).build();
    std::vector<Node> layers = backdrop_layers(T);
    layers.push_back((v(h(node(bar(12, T.ui.fg.fade(0.7f))), node(bar(9, T.ui.fg.fade(0.7f))), node(bar(14, T.ui.fg.fade(0.7f))))
                          | gap(5) | align(Align::center) | pad(0, 7) | height(12) | bg(T.ui.bg),
                      node(hline(rule)),
                      h(node(std::move(tree)), node(vline(rule)), node(std::move(chat)), node(vline(rule)), node(std::move(people))) | align(Align::stretch) | grow(1, 1) | min_size(0, 0),
                      node(hline(rule)), node(std::move(input)))
                    | align(Align::stretch) | fill_both()).build());
    // the one in use is marked on the picture, where the eye is
    if (on) layers.push_back((h(node(tick(k.selected_fg, 12))) | center | size(20, 20) | radius(10) | bg(k.selected_bg) | absolute(w - 26, 6)).build());
    Node pic = (z(std::move(layers)) | height(theme_pic_h) | fill_width() | bg(T.solid_bg) | clip | radius(u.L.r(7))).build();
    const bool hot = u.hov("theme", i);
    Node name = (text_owned(std::string{s.name}) | font(small_font(u)) | fg(on ? k.fg : quiet(u, hot ? 0.95f : 0.75f))).build();
    if (on) name = (node(std::move(name)) | bold).build();
    Node n = (v(node(std::move(pic)) | radius(u.L.r(8)) | border(on ? 3.0f : hot ? 2.0f : 1.0f, on ? k.selected_bg : paint::hair(u.L, hot ? 0.55f : 0.16f), on ? StrokeAlign::outside : StrokeAlign::inside),
                h(node(std::move(name))) | center | height(17))
              | align(Align::stretch) | gap(6) | width(w)).build();
    n.style().id = node_id("theme", i);
    n.style().cursor = CursorShape::arrow;
    return n;
}

// ── a colour ────────────────────────────────────────────────────────────

inline constexpr Vec2 color_area_size{264, 150};
inline constexpr float hue_knob = 20;

/// Parts: id + "-area" (saturation by value), "-hue", "-hex" (an entry),
/// "-pick" i (the palette), "-btn" 0 the theme's, 1 Cancel, 2 Done.
struct ColorPanel {
    std::string_view title;
    Okhsv v;
    Rgb was;                    ///< before it was opened
    std::string_view hex;       ///< as typed
    EntryOpts hex_opts;
    Rgb text, ground;           ///< what it's read as, or on
    bool themes = false;        ///< it's the theme's colour now
};
[[nodiscard]] inline Node color_panel(const Ui& u, std::string_view id, const ColorPanel& p) {
    const Look& L = u.L;
    const std::string base{id};
    const float W = color_area_size.x, H = color_area_size.y;
    const Rgb now = okhsv_to_srgb(p.v);
    constexpr int bands = 40, stops = 9;
    std::vector<Node> area;
    std::array<GradientStop, stops> st{};
    for (int y = 0; y < bands; ++y) {
        const float val = 1.0f - (static_cast<float>(y) + 0.5f) / bands;
        for (int i = 0; i < stops; ++i) st[static_cast<std::size_t>(i)] = {static_cast<float>(i) / (stops - 1), okhsv_to_srgb({p.v.h, static_cast<float>(i) / (stops - 1), val})};
        area.push_back((node(color_ramp(st, W, H / bands + 0.6f)) | absolute(0, static_cast<float>(y) * H / bands)).build());
    }
    const auto knob = [&](float x, float y, float d, Rgb c) {
        return (box() | size(d, d) | radius(d / 2) | bg(c) | border(2.5f, colors::white) | shadow(5, colors::black.fade(0.5f), {0, 1}) | absolute(x - d / 2, y - d / 2)).build();
    };
    area.push_back(knob(std::clamp(p.v.s, 0.0f, 1.0f) * W, (1 - std::clamp(p.v.v, 0.0f, 1.0f)) * H, 18, now));
    Node sq = (z(std::move(area)) | size(W, H) | radius(L.r(6)) | clip).build();
    sq.style().id = node_id(base + "-area");
    sq.style().cursor = CursorShape::crosshair;

    std::array<GradientStop, 25> hue{};
    for (std::size_t i = 0; i < hue.size(); ++i) hue[i] = {static_cast<float>(i) / 24.0f, okhsv_to_srgb({static_cast<float>(i) * 15.0f, 0.85f, 0.95f})};
    Node hs = (z(node(color_ramp(hue, W, 12)) | radius(L.r(6)) | clip | absolute(0, 4),
                 node(knob(hue_knob / 2 + p.v.h / 360.0f * (W - hue_knob), 10, hue_knob, okhsv_to_srgb({p.v.h, 0.85f, 0.95f}))))
               | size(W, 20)).build();
    hs.style().id = node_id(base + "-hue");
    hs.style().cursor = CursorShape::arrow;

    std::vector<Node> quick;
    for (std::size_t i = 0; i < 16; ++i) {
        Node q = (box() | size(13.5f, 14) | radius(L.r(3)) | bg(L.pal[static_cast<int>(i)])
                  | border(1, u.hov(base + "-pick", i) ? L.ui.fg : L.ui.fg.fade(0.15f))).build();
        q.style().id = node_id(base + "-pick", i);
        q.style().cursor = CursorShape::arrow;
        quick.push_back(std::move(q));
    }
    // before and after, side by side
    Node pair = (h(box() | size(26, 24) | bg(p.was), box() | size(26, 24) | bg(now)) | radius(L.r(5)) | clip | border(1, L.ui.fg.fade(0.2f))).build();
    EntryOpts ho = p.hex_opts;
    ho.width = 92;
    Node panel = (v(h(text_owned(std::string{p.title}) | font(L.ui_size) | bold | fg(L.ui.fg), spacer(),
                      small_text(u, p.themes ? "The theme's" : "Yours")) | align(Align::center) | fill_width(),
                    node(std::move(sq)), node(std::move(hs)), h_list(std::move(quick), 3.2f),
                    h(node(std::move(pair)), node(entry(u, base + "-hex", p.hex, std::move(ho)))) | gap(8) | align(Align::center),
                    node(contrast_readout(u, p.text, p.ground)),
                    h(node(button(u, base + "-btn", "Use theme's", {.sensitive = !p.themes}, 0)), spacer(),
                      node(button(u, base + "-btn", "Cancel", {}, 1)), node(button(u, base + "-btn", "Done", {.is_default = true}, 2)))
                        | gap(6) | align(Align::center) | fill_width())
                  | gap(10) | pad(12) | width(W + 24)).build();
    panel = paint::menu_box(L, std::move(panel));
    panel.style().id = node_id(base + "-panel");
    return panel;
}
/// About what color_panel() measures, to keep it inside its window.
inline constexpr Vec2 color_panel_size{color_area_size.x + 26, 356};

// ── questions ───────────────────────────────────────────────────────────

/// `text`'s first sentence in bold, the rest under it.
[[nodiscard]] inline std::vector<Node> message_lines(const Ui& u, std::string_view text_) {
    std::size_t cut = text_.find('\n');
    for (std::size_t i = 0; i + 1 < text_.size() && i < cut; ++i)
        if ((text_[i] == '.' || text_[i] == '?' || text_[i] == '!') && text_[i + 1] == ' ') { cut = i + 1; break; }
    std::vector<Node> v;
    const bool more = cut != std::string_view::npos && cut + 1 < text_.size();
    v.push_back(Node(text_owned(std::string{more ? text_.substr(0, cut) : text_}) | font(u.L.ui_size) | bold | fg(u.L.ui.fg) | wrap_text));
    if (more) v.push_back(Node(text_owned(std::string{text_.substr(cut + 1)}) | font(u.L.ui_size) | fg(quiet(u, 0.75f)) | wrap_text));
    return v;
}
struct AlertButton { std::string label; bool is_default = false; };
/// The program's icon, the words, `extra` under them, the buttons id_of(id, i).
[[nodiscard]] inline Node alert_dialog(const Ui& u, std::string_view id, std::string_view text_, const std::vector<AlertButton>& buttons,
                                       std::optional<Node> extra = {}) {
    std::vector<Node> words = message_lines(u, text_);
    if (extra) words.push_back((node(std::move(*extra)) | margin(4, 0, 0, 0) | fill_width()).build());
    std::vector<Node> b;
    b.push_back(Node(spacer()));
    for (std::size_t i = 0; i < buttons.size(); ++i) b.push_back(button(u, id, buttons[i].label, {.is_default = buttons[i].is_default, .min_width = 85}, i));
    return (v(h(node(logo(44)), v_list(std::move(words), 6) | grow(1, 1) | min_size(0, 0)) | gap(16) | align(Align::start) | grow(1, 1) | fill_width(),
              h_list(std::move(b), 8) | fill_width())
            | gap(14) | pad(18, 18, 16, 18) | fill_both() | bg(u.L.ui.bg)).build();
}
/// The height it needs at width `w`.
[[nodiscard]] inline float alert_height(std::string_view text_, float w, bool with_entry) {
    const float per_line = (w - 96) / 7.2f;
    float lines = 0, run = 0;
    for (const char c : text_) { if (c == '\n') { lines += 1 + std::floor(run / per_line); run = 0; } else ++run; }
    lines += 1 + std::floor(run / per_line);
    return 18 + std::max(48.0f, lines * 18 + 8 + (with_entry ? 40.0f : 0.0f)) + 14 + 30 + 18;
}

}  // namespace nx::kit::ui
