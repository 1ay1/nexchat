// SPDX-License-Identifier: MIT
// picture.cpp: a picture someone linked to, in a card over the chat. Fetched
// when it's asked for and never by itself: its site learns who looks.
//
// kitty, Ghostty and WezTerm draw it themselves, sharp and moving (kitty's
// graphics protocol). It lies over cells the card leaves empty, so the frame
// knows nothing of it. Elsewhere it's in half blocks ▀, two pixels a cell.

#include <sys/ioctl.h>
#include <unistd.h>

#include <cmath>
#include <numeric>
#include <utility>

#include "ui.hpp"

namespace nx::tui {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

std::string_view env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

/// Does the terminal draw pictures? What's between (tmux) wouldn't know where
/// they are.
bool draws_pictures() {
    static const bool yes = [] {
        for (const char* between : {"TMUX", "STY", "ZELLIJ"})
            if (!env(between).empty()) return false;
        const auto term = env("TERM");
        return term == "xterm-kitty" || term == "xterm-ghostty"
               || (env("TERM_PROGRAM") == "WezTerm" && (term == "xterm-256color" || term == "wezterm"));
    }();
    return yes;
}
/// Every pixel goes over the network.
bool remote() { return !env("SSH_CONNECTION").empty() || !env("SSH_TTY").empty(); }

/// Pixels in a cell.
std::pair<int, int> cell() {
    winsize s{};
    if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &s) != 0 || !s.ws_col || !s.ws_row || s.ws_xpixel < s.ws_col || s.ws_ypixel < s.ws_row) return {10, 20};
    return {s.ws_xpixel / s.ws_col, s.ws_ypixel / s.ws_row};
}

std::string base64(std::string_view in) {
    constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < in.size(); i += 3) {
        const auto at = [&](std::size_t k) { return k < in.size() ? static_cast<unsigned>(static_cast<unsigned char>(in[k])) : 0U; };
        const unsigned v = at(i) << 16 | at(i + 1) << 8 | at(i + 2);
        for (int s = 18; s >= 0; s -= 6) out += digits[v >> s & 63];
    }
    if (const auto over = in.size() % 3) out.replace(out.size() - (3 - over), 3 - over, 3 - over, '=');
    return out;
}

/// Its number in the terminal: one other programs there don't use.
std::string name_of(std::size_t frame) { return ",i=" + std::to_string(0x6e780000 + frame); }
/// A command to the terminal that it says nothing back to.
std::string graphics(const std::string& keys, std::string_view data = {}) {
    std::string s = "\x1b_Gq=2," + keys;
    if (!data.empty()) (s += ';') += data;
    return s + "\x1b\\";
}

/// The frame itself, in the pieces of 4096 the protocol wants.
std::string packed(const std::vector<std::uint8_t>& rgba, int w, int h, std::size_t frame) {
    bool opaque = true;
    for (std::size_t i = 3; i < rgba.size() && opaque; i += 4) opaque = rgba[i] == 255;
    std::string raw;
    if (opaque) {
        raw.reserve(rgba.size() / 4 * 3);
        for (std::size_t i = 0; i < rgba.size(); i += 4) raw.append(reinterpret_cast<const char*>(&rgba[i]), 3);
    } else {
        raw.assign(reinterpret_cast<const char*>(rgba.data()), rgba.size());
    }
    const std::string text = base64(raw);
    std::string out;
    out.reserve(text.size() + text.size() / 4096 * 16 + 64);
    for (std::size_t i = 0; i < text.size(); i += 4096) {
        const std::string more = i + 4096 < text.size() ? "m=1" : "m=0";
        out += graphics(i ? more : "a=t,f=" + std::string{opaque ? "24" : "32"} + ",s=" + std::to_string(w) + ",v=" + std::to_string(h) + name_of(frame) + "," + more,
                        std::string_view{text}.substr(i, 4096));
    }
    return out;
}

/// `rgb` in `to` rows instead of `h`: each the average of those it's made of.
std::vector<unsigned char> in_rows(const unsigned char* rgb, int w, int h, int to) {
    const auto line = static_cast<std::size_t>(w) * 3;
    std::vector<unsigned char> out(line * static_cast<std::size_t>(to));
    for (int y = 0; y < to; ++y) {
        const int from = y * h / to, end = std::max(from + 1, (y + 1) * h / to);
        for (std::size_t i = 0; i < line; ++i) {
            int sum = 0;
            for (int k = from; k < end; ++k) sum += rgb[static_cast<std::size_t>(k) * line + i];
            out[static_cast<std::size_t>(y) * line + i] = static_cast<unsigned char>(sum / (end - from));
        }
    }
    return out;
}

/// A card `cols` wide inside, at least wide enough for what it says below.
int inside(int cols, bool several, int sw) { return std::max(cols, std::min(several ? 40 : 30, std::max(1, sw - 4))); }

}  // namespace

// ── opening, stepping, closing ──────────────────────────────────────────────

void Ui::open_preview(const std::string& url, bool clicked) {
    close_preview();
    preview.straight = clicked;
    preview.opened = Clock::now();
    std::vector<std::string> links;     // the pictures of this tab, oldest first
    if (const Buffer* b = current())
        for (std::size_t i = 0; i < b->chat.size(); ++i) {
            const std::string said = strip_irc(b->chat[i].right);
            for (std::size_t from = 0; from < said.size();) {
                const auto to = std::min(said.find_first_of(" \t\n", from), said.size());
                auto word = std::string_view{said}.substr(from, to - from);
                from = to + 1;
                while (!word.empty() && std::string_view{"([{<\"'"}.contains(word.front())) word.remove_prefix(1);
                while (!word.empty() && std::string_view{".,!?:;'\">)]}"}.contains(word.back())) word.remove_suffix(1);
                std::string link{word};
                if (nx_core_url_is_image(link.c_str()) && std::ranges::find(links, link) == links.end()) links.push_back(std::move(link));
            }
        }
    auto at = std::ranges::find(links, url);
    if (at == links.end()) links = {url}, at = links.begin();
    preview.at = static_cast<std::size_t>(at - links.begin());
    preview.links = std::move(links);
    load_preview();
}

void Ui::step_preview(int by) {
    const auto to = static_cast<std::ptrdiff_t>(preview.at) + by;
    if (to < 0 || to >= std::ssize(preview.links)) return;
    auto links = std::move(preview.links);
    close_preview();
    preview.links = std::move(links);
    preview.at = static_cast<std::size_t>(to);
    load_preview();
}

void Ui::close_preview() {
    std::string gone;
    for (std::size_t i = 0; i < preview.sent; ++i) gone += graphics("a=d,d=I" + name_of(i));
    if (!gone.empty()) effects.push_back(Cmd{maya::EmitHostSequence{std::move(gone)}});
    preview = Preview{.gen = preview.gen + 1};
    dirty = true;
}

void Ui::load_preview() {
    Preview& p = preview;
    p.open = p.loading = true;
    p.url = p.links[p.at];
    dirty = true;
    if (draws_pictures()) {
        const auto [cw, ch] = cell();
        const bool far = remote();
        const nx::media::Limits limits{.w = std::clamp((W - 8) * cw, 16, far ? 800 : 1600), .h = std::clamp((H - 8) * ch, 16, far ? 600 : 1200), .moving = !far};
        nx::media::fetch(p.url, limits, [gen = p.gen](nx::media::Picture got, std::string trouble) {
            Ui& u = ui();
            if (!u.preview.open || u.preview.gen != gen) return;
            u.preview.loading = false;
            if (!trouble.empty()) return u.dirty = true, u.preview_trouble(std::move(trouble));
            // more than the terminal would keep: it stands still
            if (!got.frames.empty() && got.frames.size() * got.frames.front().rgba.size() > 200'000'000) got.frames.resize(1);
            u.preview.film = std::move(got);
            u.dirty = true;
        });
        return;
    }
    struct Ask { unsigned gen; int cw, ch, rows; };
    const int cols = std::clamp(W - 8, 10, 120), rows = std::clamp(H - 8, 4, 40);
    const auto [cw, ch] = cell();       // half of one is rarely square
    nx_core_image_fetch(p.url.c_str(), cols, std::max(1, rows * ch / cw),
        [](void* ud, int w, int h, const unsigned char* rgb, const char* err) {
            auto* a = static_cast<Ask*>(ud);
            Ui& u = ui();
            if (u.preview.open && u.preview.gen == a->gen) {
                u.preview.loading = false;
                if (rgb && w > 0 && h > 0) {
                    u.preview.w = w;
                    u.preview.h = std::clamp((h * 2 * a->cw + a->ch / 2) / a->ch, 1, a->rows * 2);
                    u.preview.rgb = in_rows(rgb, w, h, u.preview.h);
                } else {
                    u.preview_trouble(err ? err : "not an image");
                }
                u.dirty = true;
            }
            delete a;
        }, new Ask{p.gen, cw, ch, rows});
}

/// It didn't come. A click on its link was to open it: what a browser can show
/// is the browser's.
void Ui::preview_trouble(std::string why) {
    if (preview.straight && nx::media::for_browser(why)) {
        nx_core_open_url(preview.url.c_str());
        close_preview();
        return;
    }
    preview.error = std::move(why);
}

void Ui::preview_mouse(const maya::MouseEvent& m) {
    if (m.kind != maya::MouseEventKind::Press) return;
    if (m.button == MouseButton::ScrollUp || m.button == MouseButton::ScrollDown) step_preview(m.button == MouseButton::ScrollUp ? -1 : 1);
    else if (Clock::now() - preview.opened > 400ms) close_preview();     // sooner: its link was clicked twice
}

/// The card's; false: it's not one of them.
bool Ui::preview_key(const maya::KeyEvent& k) {
    const auto* sk = std::get_if<SpecialKey>(&k.key);
    const auto* ck = std::get_if<maya::CharKey>(&k.key);
    if (sk && preview.links.size() > 1 && (*sk == SpecialKey::Left || *sk == SpecialKey::Right)) return step_preview(*sk == SpecialKey::Left ? -1 : 1), true;
    if (ck && ck->codepoint == U' ' && preview.film.frames.size() > 1) return preview.paused = !preview.paused, true;
    return false;
}

// ── the terminal's own drawing ──────────────────────────────────────────────

std::optional<Ui::Place> Ui::picture_place() const {
    const auto& film = preview.film;
    if (!preview.open || film.frames.empty()) return std::nullopt;
    const auto [cw, ch] = cell();
    const int room_w = std::max(1, W - 8), room_h = std::max(1, H - 8);
    const double c = static_cast<double>(film.w) / cw, r = static_cast<double>(film.h) / ch;
    const double fit = std::min({1.0, room_w / c, room_h / r});
    const auto cells = [&](double n, int most) { return std::clamp(static_cast<int>(std::ceil(n * fit - 1e-6)), 1, most); };
    Place at{.cols = cells(c, room_w), .rows = cells(r, room_h), .screen_w = W, .screen_h = H, .scaled = fit < 1};
    const int inner = inside(at.cols, preview.links.size() > 1, W);
    at.x = std::max(0, (W - inner - 4) / 2) + 2 + (inner - at.cols) / 2;
    at.y = std::max(0, (H - at.rows - 2) / 2) + 1;
    return at;
}

/// After every message: what the terminal shows is what it should.
void Ui::settle_picture() {
    Preview& p = preview;
    const auto want = dialog.is_open() ? std::nullopt : picture_place();
    if (want != p.want) {
        p.want = want;
        if (p.shown) effects.push_back(Cmd{maya::EmitHostSequence{graphics("a=d,d=i" + name_of(*std::exchange(p.shown, std::nullopt)))}});
        // the empty card first: to WezTerm, a cell written later is one without a picture
        p.due = Clock::now() + 50ms;
        if (want) effects.push_back(Cmd::after(60ms, msg::Refresh{}));
        return;
    }
    if (!want || p.shown == p.frame || Clock::now() < p.due) return;
    std::string out;
    if (p.frame >= p.sent) {
        auto& f = p.film.frames[p.frame];
        out = packed(f.rgba, p.film.w, p.film.h, p.frame);
        f.rgba = {};                    // the terminal has it now
        p.sent = p.frame + 1;
    }
    out += "\x1b" "7\x1b[" + std::to_string(want->y + 1) + ";" + std::to_string(want->x + 1) + "H";
    out += graphics("a=p,p=1,C=1" + name_of(p.frame)
                    + (want->scaled ? ",c=" + std::to_string(want->cols) + ",r=" + std::to_string(want->rows) : ""));
    if (p.shown) out += graphics("a=d,d=i" + name_of(*p.shown));
    out += "\x1b" "8";
    p.shown = p.frame;
    effects.push_back(Cmd{maya::EmitHostSequence{std::move(out)}});
}

std::optional<std::chrono::milliseconds> Ui::film_wait() const {
    const Preview& p = preview;
    if (!p.shown || p.paused || !focused || p.film.frames.size() < 2) return std::nullopt;
    // the first time round each is sent: no faster than a terminal reads (40 MB/s)
    const auto next = p.film.frames[(p.frame + 1) % p.film.frames.size()].rgba.size();
    return std::chrono::milliseconds{std::max({p.film.frames[p.frame].ms, 20, static_cast<int>(next / 30'000)})};
}

void Ui::film_step() {
    if (preview.film.frames.size() > 1) preview.frame = (preview.frame + 1) % preview.film.frames.size();
}

// ── the card ────────────────────────────────────────────────────────────────

maya::Element Ui::preview_element(int sw, int sh) const {
    using namespace maya::dsl;
    const Preview& p = preview;
    const bool several = p.links.size() > 1;
    std::vector<Rich> body;
    int inner = 0;
    if (const auto at = picture_place()) {
        inner = inside(at->cols, several, sw);
        body.assign(static_cast<std::size_t>(at->rows), Rich{}.fit(inner));
    } else if (p.loading || !p.error.empty() || p.rgb.empty()) {
        const std::string t = p.loading ? "loading…" : "can't show it: " + p.error;
        inner = std::min(inside(display_width(t) + 2, several, sw), std::max(10, sw - 4));
        body.push_back(Rich{t, role::muted()}.fit(inner));
    } else {
        const int cols = std::min(p.w, std::max(1, sw - 4));
        inner = inside(cols, several, sw);
        const int rows = std::min((p.h + 1) / 2, std::max(1, sh - 4));
        auto px = [&](int x, int y) {
            if (y >= p.h) y = p.h - 1;
            const unsigned char* c = &p.rgb[(static_cast<std::size_t>(y) * p.w + x) * 3];
            return maya::Color::rgb(c[0], c[1], c[2]);
        };
        for (int r = 0; r < rows; ++r) {
            Rich row{std::string(static_cast<std::size_t>((inner - cols) / 2), ' '), role::text()};
            for (int x = 0; x < cols; ++x)
                row.append("▀", Style{}.with_fg(px(x, r * 2)).with_bg(px(x, r * 2 + 1)));
            body.push_back(row.fit(inner));
        }
    }
    const int w = inner + 4;
    std::vector<Rich> card;
    Rich top{"╭─ ", role::border()};
    std::string title = p.url;
    if (display_width(title) > w - 8) title = Rich{title}.take(std::max(1, w - 9)).text + "…";
    top.append(title, role::text());
    top.append(" ", role::border());
    std::string fill;
    for (int i = top.width(); i < w - 1; ++i) fill += "─";
    top.append(fill, role::border());
    top.append("╮", role::border());
    card.push_back(std::move(top));
    for (auto& r : body) {
        Rich row{"│ ", role::border()};
        row.append(r);
        row.append(" │", role::border());
        card.push_back(std::move(row));
    }
    Rich foot{"╰", role::border()};
    const std::string which = several ? " ←→ " + std::to_string(p.at + 1) + "/" + std::to_string(p.links.size()) + " ·" : "";
    const Rich hint{which + " Esc close · Enter open ", role::muted()};
    std::string f2;
    for (int i = 1 + hint.width(); i < w - 2; ++i) f2 += "─";
    foot.append(f2 + "─", role::border());
    foot.append(hint);
    foot.append("╯", role::border());
    card.push_back(foot.fit(w));
    const int x = std::max(0, (sw - w) / 2), y = std::max(0, (sh - static_cast<int>(card.size())) / 2);
    return (v(stack_rows(card)) | padding(y, 0, 0, x)).build();
}

}  // namespace nx::tui
