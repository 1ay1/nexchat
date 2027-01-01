// SPDX-License-Identifier: MIT
#pragma once
// viewer.hpp — a picture someone linked to, over the whole window
//
//   "view"              all of it, dimmed: a click beside the picture closes it
//   "view", 1           the picture: a click is a closer look, and back; the
//                       wheel zooms, a drag moves it
//   "view-step", 0 / 1  the picture before and the one after, at the sides
//   "view-do"           the buttons (ViewerDo)
//   under the picture   its name and site, its size and kind, and the buttons

#include "base.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace nx::kit::ui {

/// The texture slot the picture lives in, a frame at a time.
inline constexpr std::uint32_t viewer_texture = 0x1cc1;

struct ViewerState {
    bool        open = false, loading = false, paused = false;
    std::string url, trouble;           ///< trouble: why there's no picture
    std::string kind;                   ///< "GIF"
    int         w = 0, h = 0;           ///< the file's own size; 0: there's none to show
    int         frames = 0;
    int         at = 0, count = 1;      ///< which of the pictures linked to in this chat
    float       zoom = 0;               ///< of its own size; 0: all of it is in the window
    Vec2        spot{}, on{};           ///< bigger than the window: its pixel `on` is at `spot`, as far as its edges let it
    bool        held = false;           ///< by the zoom, for as long as the pointer stays there
    bool        copied = false;         ///< its link, just now
};
enum class ViewerDo : std::uint8_t { pause, save, copy, browser, close };

inline constexpr float viewer_most = 8;     ///< times its own size
[[nodiscard]] inline float viewer_foot(float ui_size) { return std::round(ui_size * 3.8f); }

/// Where the picture is, and how big: k times its own size.
struct ViewerPlace { float x = 0, y = 0, w = 0, h = 0, k = 1; };
/// The zoom that has all of it in the window.
[[nodiscard]] inline float viewer_fit(const ViewerState& s, Vec2 win, float ui_size) {
    const float room_w = std::max(win.x - 2 * 52, 40.0f), room_h = std::max(win.y - viewer_foot(ui_size) - 20, 40.0f);
    return std::min({1.0f, room_w / static_cast<float>(std::max(s.w, 1)), room_h / static_cast<float>(std::max(s.h, 1))});
}
[[nodiscard]] inline ViewerPlace viewer_place(const ViewerState& s, Vec2 win, float ui_size) {
    ViewerPlace p;
    const float tall = win.y - viewer_foot(ui_size);
    p.k = s.zoom > 0 ? s.zoom : viewer_fit(s, win, ui_size);
    p.w = std::max(static_cast<float>(s.w) * p.k, 1.0f), p.h = std::max(static_cast<float>(s.h) * p.k, 1.0f);
    // in the middle, or no further than its edge at the window's
    const auto along = [](float room, float size_, float from) { return size_ <= room ? (room - size_) / 2 : std::clamp(from, room - size_, 0.0f); };
    p.x = along(win.x, p.w, s.spot.x - s.on.x * p.k);
    p.y = along(tall, p.h, s.spot.y - s.on.y * p.k);
    return p;
}
/// What's at `at` now is what stays there.
inline void viewer_hold(ViewerState& s, Vec2 at, Vec2 win, float ui_size) {
    const ViewerPlace p = viewer_place(s, win, ui_size);
    s.spot = at, s.on = {(at.x - p.x) / p.k, (at.y - p.y) / p.k}, s.held = false;
}
/// All of it is there, or as good as: a click is a closer look.
[[nodiscard]] inline bool viewer_far(const ViewerState& s, Vec2 win, float ui_size) { return s.zoom <= viewer_fit(s, win, ui_size) * 1.05f; }
/// k times its own size, with what's at `at` staying there.
inline void viewer_zoom(ViewerState& s, float k, Vec2 at, Vec2 win, float ui_size) {
    if (s.w <= 0) return;
    k = std::min(k, viewer_most);
    if (k <= viewer_fit(s, win, ui_size)) { s.zoom = 0, s.held = false; return; }
    // the same pixel for as long as the pointer is: while the edges keep it from there, it isn't forgotten
    if (!s.held || at != s.spot) viewer_hold(s, at, win, ui_size);
    s.held = true;
    s.zoom = k;
}

/// "https://example.org/a/cat.png?x" is cat.png, of example.org.
[[nodiscard]] inline std::pair<std::string, std::string> picture_name(std::string_view url) {
    if (const auto at = url.find("://"); at != url.npos) url.remove_prefix(at + 3);
    const auto site = url.substr(0, url.find('/'));
    url = url.substr(0, url.find_first_of("?#"));
    const auto slash = url.rfind('/');
    return {std::string{slash == url.npos ? url : url.substr(slash + 1)}, std::string{site}};
}

[[nodiscard]] inline Node viewer_panel(const Ui& u, const ViewerState& s) {
    const Look& L = u.L;
    const Vec2 win = u.c.size;
    const float fs = L.ui_size, small = std::round(fs * 0.833f), foot = viewer_foot(fs);
    const Rgb ink = colors::white, quiet = colors::white.fade(0.65f);
    const float room_h = std::max(win.y - foot - 20, 40.0f);

    std::vector<Node> layers;
    layers.push_back((box() | fill_both() | bg(colors::black.fade(0.92f))).build());
    float k = 1;
    if (s.w > 0) {
        ViewerPlace p = viewer_place(s, win, fs);
        k = p.k;
        // sharp where its pixels are the screen's; between, whole pixels would make it tremble
        if (s.zoom <= 0 || k == std::floor(k)) for (float* v : {&p.x, &p.y, &p.w, &p.h}) *v = std::round(*v);
        // grey shows through one that's see-through, whatever its own colours are
        layers.push_back((box() | size(p.w, p.h) | bg(hex(0x808080)) | absolute(p.x, p.y)).build());
        Node picture = (image(viewer_texture) | size(p.w, p.h) | absolute(p.x, p.y)).build();
        picture.style().id = node_id("view", 1);
        picture.style().cursor = viewer_far(s, win, fs) ? CursorShape::zoom_in : u.pressed(node_id("view", 1)) ? CursorShape::grabbing : CursorShape::grab;
        layers.push_back(std::move(picture));
    } else {
        const std::string said = s.loading ? "Loading\u2026" : "No picture: " + s.trouble;
        layers.push_back((h(text_owned(said) | font(fs) | fg(quiet)) | center | size(win.x, room_h) | absolute(0, 10)).build());
    }

    const auto [name, site] = picture_name(s.url);
    std::string about;
    if (s.count > 1) about = std::to_string(s.at + 1) + " of " + std::to_string(s.count) + " \u00b7 ";
    about += site;
    if (s.w > 0) about += " \u00b7 " + std::to_string(s.w) + " \u00d7 " + std::to_string(s.h);
    if (s.w > 0 && !s.kind.empty()) about += " \u00b7 " + s.kind;
    if (s.zoom > 0) about += " \u00b7 " + std::to_string(static_cast<int>(std::round(k * 100))) + "%";
    const auto line = [&](const std::string& t, float size_, Rgb c) { return (text_owned(t) | font(size_) | fg(c) | ellipsis | min_size(0, 0)).build(); };
    std::vector<Node> lines;
    lines.push_back(line(name.empty() ? s.url : name, fs, ink));
    lines.push_back(line(about, small, quiet));
    std::vector<Node> row;
    row.push_back((v_list(std::move(lines), 2) | justify(Justify::center) | grow(1, 1) | min_size(0, 0)).build());
    const auto button_ = [&](ViewerDo what, const char* label) {
        const auto i = static_cast<std::size_t>(what);
        Node b = (h(text_owned(label) | font(fs) | fg(ink)) | center | pad(5, 11) | radius(L.r(6)) | grow(0, 0) | bg(ink.fade(u.hov("view-do", i) ? 0.26f : 0.12f))).build();
        b.style().id = node_id("view-do", i);
        b.style().cursor = CursorShape::arrow;
        row.push_back(std::move(b));
    };
    // a narrow window has the ones without a well-known key
    if (s.frames > 1 && s.w > 0) button_(ViewerDo::pause, s.paused ? "Play" : "Pause");
    if (s.w > 0 && win.x > 480) button_(ViewerDo::save, "Save");
    if (win.x > 620) button_(ViewerDo::copy, s.copied ? "Copied" : "Copy Link");
    button_(ViewerDo::browser, "Browser");
    button_(ViewerDo::close, "Close");
    layers.push_back((h_list(std::move(row), 8) | align(Align::center) | pad(0, 14) | size(win.x, foot) | bg(colors::black) | absolute(0, win.y - foot)).build());

    for (std::size_t i = 0; i < 2 && s.count > 1; ++i) {
        if (i == 0 ? s.at <= 0 : s.at + 1 >= s.count) continue;
        Node step = (h(text_owned(i == 0 ? "\u2039" : "\u203a") | font(std::round(fs * 1.8f)) | fg(ink)) | center | size(36, 56) | radius(L.r(8))
                     | bg(ink.fade(u.hov("view-step", i) ? 0.22f : 0.08f)) | absolute(i == 0 ? 8.0f : win.x - 44, std::round(10 + (room_h - 56) / 2))).build();
        step.style().id = node_id("view-step", i);
        step.style().cursor = CursorShape::arrow;
        layers.push_back(std::move(step));
    }
    Node all = (z(std::move(layers)) | fill_both()).build();
    all.style().id = node_id("view");
    all.style().cursor = CursorShape::arrow;
    return all;
}

}  // namespace nx::kit::ui
