// SPDX-License-Identifier: MIT
// viewer.cpp: a picture someone linked to, in the window. Fetched when it's
// asked for and never by itself: its site learns who looks.

#include "app.hpp"
#include "image/decode.hpp"

namespace nx::gui {
namespace {

std::vector<std::string>               links;       // the pictures of this chat, oldest first
std::vector<jaal::shared<ImageData>>   film;
std::vector<int>                       times;       // of its frames, in milliseconds
std::size_t                            frame = 0;
unsigned                               asked = 0;   // an answer to an older question is dropped
bool                                   fresh = false;   // the renderer doesn't have this frame yet
bool                                   straight = false;   // a click on its link: what isn't a picture goes to the browser
bool                                   whole = false;   // every pixel was asked for
Vec2                                   pan_from{};      // of the drag
bool                                   panned = false;  // the click that ends it isn't one

/// One pixel in the picture's place: it's let go of.
void let_go() {
    film.clear();
    times.clear();
    frame = 0;
    ImageData none;
    none.width = none.height = 1;
    none.rgba.assign(4, 0);
    film.push_back(jaal::shared<ImageData>::make(std::move(none)));
    fresh = true;
}

void take_film(nx::media::Picture p) {
    film.clear();
    times.clear();
    for (auto& f : p.frames) {
        ImageData d;
        d.width = p.w, d.height = p.h;
        d.rgba = std::move(f.rgba);
        film.push_back(jaal::shared<ImageData>::make(std::move(d)));
        times.push_back(f.ms);
    }
    fresh = true;
}

void load() {
    ViewerState& v = state().win.viewer;
    const int at = v.at, count = v.count;
    v = {.open = true, .loading = true, .url = links[static_cast<std::size_t>(at)], .at = at, .count = count};
    whole = false;
    let_go();
    // as many pixels as there's room for, on a sharp screen too
    const Vec2 room = w().pixels;
    const nx::media::Limits limits{.w = std::clamp(static_cast<int>(room.x), 640, 3840), .h = std::clamp(static_cast<int>(room.y), 480, 2160)};
    nx::media::fetch(v.url, limits, [mine = ++asked](nx::media::Picture p, std::string trouble) {
        ViewerState& now = state().win.viewer;
        if (!now.open || mine != asked) return;
        now.loading = false;
        if (straight && nx::media::for_browser(trouble)) {
            nx_core_open_url(now.url.c_str());
            viewer_close();
            return;
        }
        now.trouble = std::move(trouble);
        if (p.frames.empty()) return;
        now.w = p.full_w, now.h = p.full_h, now.kind = p.kind, now.frames = static_cast<int>(p.frames.size());
        take_film(std::move(p));
    });
}

/// Zoomed in past the pixels there are: all of them, if the file has more.
void sharpen() {
    const ViewerState& v = state().win.viewer;
    if (whole || film.size() != 1 || v.w <= film[0].get().width) return;
    if (v.zoom * static_cast<float>(v.w) * ctx().dpi_scale <= static_cast<float>(film[0].get().width)) return;
    whole = true;
    nx::media::fetch(v.url, {.w = 4096, .h = 4096, .moving = false}, [mine = asked](nx::media::Picture p, const std::string&) {
        if (state().win.viewer.open && mine == asked && !p.frames.empty()) take_film(std::move(p));
    });
}

void zoom_to(float k, Vec2 at) {
    viewer_zoom(state().win.viewer, k, at, ctx().size, look().ui_size);
    sharpen();
}
float zoom_now() { return viewer_place(state().win.viewer, ctx().size, look().ui_size).k; }
Vec2 middle() { return {ctx().size.x / 2, (ctx().size.y - viewer_foot(look().ui_size)) / 2}; }

void step(int by) {
    ViewerState& v = state().win.viewer;
    const int to = std::clamp(v.at + by, 0, v.count - 1);
    if (to == v.at) return;
    v.at = to;
    straight = false;
    load();
}

Cmd viewer_do(ViewerDo what) {
    ViewerState& v = state().win.viewer;
    switch (what) {
        case ViewerDo::pause: v.paused = !v.paused; break;
        case ViewerDo::save: {
            if (v.w <= 0) break;
            std::string name = picture_name(v.url).first;
            if (name.empty() || name.front() == '.') name = "picture";
            ask_file("Save the picture as:", name, NX_FILE_SAVE, [save = nx::media::saver(v.url)](bool ok, const std::string& p) { if (ok && !p.empty() && !save(p)) tell("Can't write " + p); });
            break;
        }
        case ViewerDo::copy: v.copied = true; return Cmd{WriteClipboard{v.url}};
        case ViewerDo::browser: nx_core_open_url(v.url.c_str()); [[fallthrough]];
        case ViewerDo::close: viewer_close();
    }
    return {};
}

}  // namespace

bool is_picture(const std::string& url) { return pref("gui_url_preview") != 0 && nx_core_url_is_image(url.c_str()) != 0; }

void viewer_open(const std::string& url, bool clicked) {
    straight = clicked;
    MainWindowState& m = state().win;
    links.clear();
    for (const ChatLine& l : m.sess.chat.lines) {
        const std::string said = strip_irc(l.text);
        for (std::size_t from = 0; from < said.size();) {
            const auto to = std::min(said.find_first_of(" \t\n", from), said.size());
            auto word = std::string_view{said}.substr(from, to - from);
            from = to + 1;
            while (!word.empty() && std::string_view{"([{<\"'"}.contains(word.front())) word.remove_prefix(1);
            if (word.empty() || !nx::kit::ui::detail::is_url(word)) continue;
            if (std::string link = nx::kit::ui::detail::url_of(word); is_picture(link) && std::ranges::find(links, link) == links.end()) links.push_back(std::move(link));
        }
    }
    auto at = std::ranges::find(links, url);
    if (at == links.end()) links = {url}, at = links.begin();
    m.viewer = {.at = static_cast<int>(at - links.begin()), .count = static_cast<int>(links.size())};
    load();
}

void viewer_close() {
    state().win.viewer = {};
    links.clear();
    ++asked;
    let_go();
}

std::optional<std::chrono::milliseconds> viewer_wait() {
    const ViewerState& v = state().win.viewer;
    if (!v.open || v.paused || times.size() < 2 || !state().focused) return std::nullopt;
    return std::chrono::milliseconds{std::max(times[frame], 20)};
}

std::optional<UploadImage> viewer_frame() {
    if (film.empty()) return std::nullopt;
    return upload(viewer_texture, film[frame]);
}

std::optional<UploadImage> viewer_upload() { return std::exchange(fresh, false) ? viewer_frame() : std::nullopt; }

Cmd App::handle(msg::Film) {
    if (times.size() > 1) frame = (frame + 1) % times.size(), fresh = true;
    return {};
}

Cmd App::viewer_click(const msg::Click& c) {
    if (c.right) return {};
    if (const int i = which(c.node, "view-step", 2); i >= 0) step(i == 0 ? -1 : 1);
    else if (const int i = which(c.node, "view-do", 5); i >= 0) return viewer_do(static_cast<ViewerDo>(i));
    else if (c.count > 1 || std::exchange(panned, false)) ;       // its link was clicked twice; a drag's end
    else if (c.node != node_id("view", 1)) viewer_close();
    // all of it, or its own size; twice that, when those are the same
    else if (state().win.viewer.zoom > 0) zoom_to(0, w().pointer);
    else zoom_to(zoom_now() < 0.99f ? 1.0f : 2.0f, w().pointer);
    return {};
}

void App::viewer_press() {
    const ViewerPlace p = viewer_place(state().win.viewer, ctx().size, look().ui_size);
    state().win.viewer.pan = {p.x - std::round((ctx().size.x - p.w) / 2), p.y - std::round((ctx().size.y - viewer_foot(look().ui_size) - p.h) / 2)};
    pan_from = state().win.viewer.pan;
    panned = false;
}

void App::viewer_drag(const msg::Drag& d) {
    ViewerState& v = state().win.viewer;
    if (d.node != node_id("view", 1) || (!panned && std::hypot(d.travel.x, d.travel.y) < 4)) return;
    panned = true;
    if (v.zoom > 0) v.pan = {pan_from.x + d.travel.x, pan_from.y + d.travel.y};
}

void App::viewer_wheel(const msg::Wheel& e) {
    if (state().win.viewer.w > 0 && e.delta.y != 0) zoom_to(zoom_now() * std::exp(std::clamp(e.delta.y, -120.0f, 120.0f) * 0.004f), w().pointer);
}

Cmd App::viewer_key(const msg::KeyDown& k) {
    if (k.mods.ctrl || k.mods.super) {
        if (k.key == Key::c) return viewer_do(ViewerDo::copy);
        if (k.key == Key::s) return viewer_do(ViewerDo::save);
    }
    if (k.key == Key::escape) viewer_close();
    else if (k.key == Key::left) step(-1);
    else if (k.key == Key::right) step(1);
    else if (k.key == Key::equal) zoom_to(zoom_now() * 1.25f, middle());
    else if (k.key == Key::minus) zoom_to(zoom_now() / 1.25f, middle());
    else if (k.key == Key::n0) zoom_to(0, middle());
    else if (k.key == Key::n1) zoom_to(1, middle());
    else if (k.key == Key::space) return viewer_do(ViewerDo::pause);
    else if (k.key == Key::enter) return viewer_do(ViewerDo::browser);
    return {};
}

}  // namespace nx::gui
