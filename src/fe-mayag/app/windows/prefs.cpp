// SPDX-License-Identifier: MIT
// prefs.cpp: Preferences: HexChat's pages and options (prefs_table.hpp), with
// a search over all of them, the themes as pictures, and a picker for whatever
// is chosen rather than typed.
//
// A change applies at once and is saved with it. Every option has one number,
// its place in the whole table: node "pref" n is its control, on any page.

#include "tools.hpp"

#include "prefs_table.hpp"

#include "fonts.hpp"
#include "pickers.hpp"

#include "lists.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <random>
#include <sstream>

namespace nx::gui {

using namespace mayag;

Look look();     // app.cpp: the look as it's drawn now

namespace {

struct Page { std::string group, name; };
struct Def { const PrefDef* d; std::string page, section; };

constexpr float side_w = 184, control_w = 230, zoom_w = 150;
constexpr int zoom_min = 50, zoom_max = 300;

struct {
    int page = 0;
    ScrollState scroll{};
    std::string find;
    std::vector<float> find_xs;
    std::map<std::size_t, std::string> text;            // the entries, as typed
    std::map<std::size_t, std::vector<float>> xs;
    bool sounds_set = false;                            // Sounds: only the events that have one
    std::string font_size[2];                           // the chat font's and the window's, while it's typed
    std::vector<float> font_size_xs[2];
    // the Theme page
    std::string theme_find;
    std::vector<float> theme_find_xs;
    int theme_kind = 0;                                 // 0 all, else theme_kinds[n - 1]
    std::string theme_was;                              // what Undo goes back to
    int theme_cols = 3;                                 // as last drawn
    Tracked theme_grid{.glue = true}, area{.glue = true};
} g;

/// The table's pages, with Sounds where HexChat has it, and the themes.
const std::vector<Page>& pages() {
    static const auto all = [] {
        std::vector<Page> v;
        for (const PrefPage& p : pref_table()) {
            v.push_back({std::string{p.group}, std::string{p.name}});
            if (p.name == "Appearance") v.push_back({"", "Theme"});
            if (p.name == "Alerts") v.push_back({"", "Sounds"});
        }
        return v;
    }();
    return all;
}
const std::vector<Def>& defs() {
    static const auto all = [] {
        std::vector<Def> v;
        for (const PrefPage& p : pref_table()) {
            std::string section;
            for (const PrefDef& d : p.rows) {
                if (d.kind == PrefDef::header) section = d.label;
                v.push_back({&d, std::string{p.name}, section});
            }
        }
        return v;
    }();
    return all;
}
const std::string& page_name() { return pages()[static_cast<std::size_t>(g.page)].name; }
std::string conf(const PrefDef& d) { return std::string{d.conf}; }
bool is_number(const PrefDef& d) { return d.kind == PrefDef::number || d.kind == PrefDef::percent; }
bool is_entry(const PrefDef& d) {
    return is_number(d) || d.kind == PrefDef::text || d.kind == PrefDef::password || d.kind == PrefDef::file || d.kind == PrefDef::folder;
}
std::string lower(std::string_view s) {
    std::string r{s};
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
/// "Font:" -> "Font": a classic form puts the colon back, a card has none
std::string_view title_of(const PrefDef& d) { return d.label.ends_with(':') ? d.label.substr(0, d.label.size() - 1) : d.label; }

void load_text() {
    for (std::size_t i = 0; i < defs().size(); ++i) {
        const PrefDef& d = *defs()[i].d;
        if (!is_entry(d)) continue;
        g.text[i] = is_number(d) ? std::to_string(pref(conf(d).c_str())) : pref_str(conf(d).c_str());
        g.xs[i];
    }
}
void changed() {
    state().menus_stale = true;
    state().read_prefs();
    nx_core_prefs_save();
}
void set_number(std::size_t i, int n) {
    nx_core_pref_set_int(conf(*defs()[i].d).c_str(), n);
    g.text[i] = std::to_string(n);
    if (entry_state().is("pref", i)) entry_state() = {};
}
int step_of(const PrefDef& d) {
    return d.conf == "text_zoom" ? 10 : d.max >= 10000000 ? 1024 : d.conf == "text_max_lines" ? 500 : d.unit == "minutes." ? 5 : 1;
}

/// The choices there are: a table's empty one is a reserved number.
struct Menu { std::vector<std::string> names; std::vector<int> values; int at = -1; };
Menu menu_of(const PrefDef& d) {
    Menu m;
    const int now = pref(conf(d).c_str());
    for (std::size_t j = 0; j < d.choices.size(); ++j) {
        if (d.choices[j].empty()) continue;
        if (static_cast<int>(j) == now) m.at = static_cast<int>(m.names.size());
        m.names.emplace_back(d.choices[j]);
        m.values.push_back(static_cast<int>(j));
    }
    return m;
}
/// Few and short enough to show side by side.
bool side_by_side(const Menu& m) {
    std::size_t letters = 0;
    for (const std::string& n : m.names) letters += n.size();
    return m.names.size() <= 4 && letters <= 26;
}

// ── the fonts: the chat's "Monospace 9" (0), the window's own "Inter 10" (1) ──

struct Font { std::string family; int size; };
constexpr const char* font_conf[] = {"text_font", "gui_font"};
/// The window's font when none is chosen: the desktop's, as it's drawn now.
std::string system_font_name() {
    const std::string& now = nx::kit::app::ui_font_now();
    return now.empty() ? nx::kit::app::default_ui_font() : now;
}
int system_font_size() { return static_cast<int>(std::lround(look().ui_size * 3.0f / 4.0f)); }
Font font_now(int k = 0) {
    const std::string f = pref_str(font_conf[k]);
    const auto sp = f.rfind(' ');
    const int size = sp == std::string::npos ? 0 : std::atoi(f.c_str() + sp + 1);
    if (k == 1) return f.empty() ? Font{"", system_font_size()} : size > 0 ? Font{f.substr(0, sp), size} : Font{f, system_font_size()};
    return size > 0 ? Font{f.substr(0, sp), size} : Font{f.empty() ? "Monospace" : f, 9};
}
void set_font(const Font& f, int k = 0) {
    // the window's: no family is the system's, and its size goes with it unless another was asked for
    nx_core_pref_set_str(font_conf[k], k == 1 && f.family.empty() ? "" : (f.family + " " + std::to_string(f.size)).c_str());
    changed();
}
const std::vector<std::string>& font_names(int k = 0) {
    static const auto chat = [] {
        std::vector<std::string> v = nx::kit::app::chat_font_families();
        v.front() = "Default (" + v.front() + ")";
        return v;
    }();
    static const auto ui = [] {
        std::vector<std::string> v = nx::kit::app::ui_font_families();
        v.insert(v.begin(), "System (" + system_font_name() + ")");
        return v;
    }();
    return k == 1 ? ui : chat;
}
std::string font_label(int k = 0) {
    const std::string f = font_now(k).family;
    if (k == 1) return f.empty() ? "System (" + system_font_name() + ")" : f;
    return f == "Monospace" ? font_names().front() : f;
}

// ── themes and colours ──────────────────────────────────────────────────

const std::vector<std::string> dark_names{"System", "Light", "Dark"};
int dark_choice() {
    const char* v = nx_core_tui_get("gui_dark");
    return v && *v ? std::clamp(std::atoi(v), 0, 2) : 0;
}

/// Every word of `find` is in its name, its shelf or what's said of it.
bool theme_has(const Skin& s, const std::string& find) {
    const std::string all = lower(s.name) + ' ' + lower(s.kind) + ' ' + lower(s.about);
    std::istringstream words{find};
    for (std::string w; words >> w;) if (all.find(w) == std::string::npos) return false;
    return true;
}
/// The themes the page shows, a shelf each: places in skins().
struct Shelf { std::string_view kind; std::vector<std::size_t> themes; };
std::vector<Shelf> shelves() {
    std::vector<Shelf> out;
    const std::string find = lower(g.theme_find);
    for (std::size_t n = 0; n < theme_kinds.size(); ++n) {
        if (g.theme_kind != 0 && g.theme_kind != static_cast<int>(n) + 1) continue;
        Shelf x{theme_kinds[n], {}};
        for (std::size_t i = 0; i < skins().size(); ++i) if (skins()[i].kind == x.kind && theme_has(skins()[i], find)) x.themes.push_back(i);
        if (!x.themes.empty()) out.push_back(std::move(x));
    }
    return out;
}
constexpr float shelf_h = 28, card_gap = 14;
std::size_t theme_now() { return static_cast<std::size_t>(&find_skin(state().theme) - skins().data()); }

void use_theme(std::size_t i) {
    if (i >= skins().size() || i == theme_now()) return;
    g.theme_was = skins()[theme_now()].id;
    nx_core_tui_set("gui_theme", std::string{skins()[i].id}.c_str());
    state().read_prefs();
}
/// The page scrolled so that the theme in use is in sight.
void show_theme() {
    if (!g.theme_grid.ready() || !g.area.ready()) return;
    float y = g.theme_grid.rect().origin.y - g.area.rect().origin.y + g.scroll.offset.y;
    for (const Shelf& s : shelves()) {
        y += shelf_h;
        for (std::size_t n = 0; n < s.themes.size(); ++n)
            if (s.themes[n] == theme_now()) {
                // the first row comes with its heading
                const auto row = n / static_cast<std::size_t>(g.theme_cols);
                const float head = row == 0 ? shelf_h : 0, at = y + static_cast<float>(row) * (theme_card_h + card_gap);
                g.scroll.reveal(Rect{{0, at - head}, {1, theme_card_h + head}}, card_gap);
                return;
            }
        y += static_cast<float>((s.themes.size() - 1) / static_cast<std::size_t>(g.theme_cols) + 1) * (theme_card_h + card_gap);
    }
}

/// Cards side by side, as wide as `cols` of them fill the page.
std::vector<Node> theme_lines(const Ui& u, const std::vector<std::size_t>& themes, int cols) {
    const float w = std::floor((u.card_w - 6 - card_gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
    std::vector<Node> out, line;
    for (const std::size_t i : themes) {
        const bool on = i == theme_now(), hot = u.hov("theme", i);
        line.push_back(u.memo(MemoKey{}.add(std::string_view{"theme"}).add(i).add(state().dark).add(on).add(hot).add(w), [&] { return theme_card(u, skins()[i], state().dark, on, i, w); }));
        if (static_cast<int>(line.size()) == cols || i == themes.back())
            out.push_back((h_list(std::exchange(line, {}), card_gap) | pad(0, 3, card_gap, 3) | height(theme_card_h + card_gap)).build());
    }
    return out;
}
int theme_columns(const Ui& u) { return std::max(2, static_cast<int>(u.card_w / 176)); }

std::vector<Node> theme_rows(const Ui& u) {
    std::vector<Node> out;
    out.push_back(form_box(u, nodes(form_row(u, "Light or dark", "System follows the desktop's setting", segmented(u, "pref-dark", dark_names, dark_choice())))));

    // the one in use, and ways to another
    const Skin& now = skins()[theme_now()];
    Node ways = (h(node(button(u, "theme-do", "Surprise Me", {}, 0)), node(button(u, "theme-do", "Undo", {.sensitive = !g.theme_was.empty()}, 1))) | gap(6)).build();
    Node says = (v(text_owned(std::string{now.name}) | font(u.L.ui_size + 1) | bold | fg(u.L.ui.fg), node(Node(small_text(u, now.about)))) | gap(1)).build();
    says.style().layout.width = px(std::max(u.card_w - u.width_of(ways) - 18, 100.0f));
    out.push_back((h(node(std::move(says)), node(std::move(ways))) | gap(12) | align(Align::center) | pad(8, 3, 2, 3) | fill_width()).build());
    int own = 0;
    for (int i = 0; i < NX_COLORS; ++i) own += nx_color_get(i) >= 0;
    if (own > 0)
        out.push_back((h(node(note_row(u, (own == 1 ? std::string{"One color is"} : std::to_string(own) + " colors are") + " your own, and stay whatever the theme is.", button(u, "pref-colreset", "Reset all colors")))) | pad(0, 3) | fill_width()).build());

    EntryOpts fo = entry_opts("theme-find", 0, &g.theme_find_xs);
    fo.placeholder = "Find a theme: neon, paper, blue\u2026";
    out.push_back((h(node(search_field(u, "theme-find", g.theme_find, std::move(fo)))) | pad(4, 3, 0, 3) | fill_width()).build());
    std::vector<Node> chips;
    for (std::size_t i = 0; i <= theme_kinds.size(); ++i) {
        const bool on = static_cast<int>(i) == g.theme_kind, hot = u.hov("theme-kind", i);
        Node c = (h(text_owned(std::string{i ? theme_kinds[i - 1] : "All"}) | font(small_font(u) + 1) | fg(on ? u.L.ui.selected_fg : quiet(u, hot ? 1.0f : 0.8f)))
                  | center | pad(0, 10) | height(24) | radius(u.L.r(12)) | bg(on ? u.L.ui.selected_bg : paint::hair(u.L, hot ? 0.12f : 0.06f))).build();
        c.style().id = node_id("theme-kind", i);
        c.style().cursor = CursorShape::arrow;
        chips.push_back(std::move(c));
    }
    Node bar = (h_list(std::move(chips), 6) | pad(2, 3) | fill_width()).build();
    bar.style().layout.wrap = true;
    out.push_back(std::move(bar));

    const std::vector<Shelf> all = shelves();
    const int cols = g.theme_cols = theme_columns(u);
    std::vector<Node> grid;
    for (const Shelf& s : all) {
        grid.push_back((h(text_owned(std::string{s.kind}) | font(u.L.ui_size) | bold | fg(u.L.ui.fg), text_owned(std::to_string(s.themes.size())) | font(small_font(u)) | fg(quiet(u)))
                        | gap(7) | align(Align::center) | pad(0, 3) | height(shelf_h)).build());
        for (Node& n : theme_lines(u, s.themes, cols)) grid.push_back(std::move(n));
    }
    if (all.empty()) grid.push_back((node(empty_state(u, "No such theme", "Try a color or a mood, or another shelf.")) | height(200) | fill_width()).build());
    Node shown = (v_list(std::move(grid)) | fill_width()).build();
    shown.style().id = node_id("theme-grid");
    u.c.track(g.theme_grid, node_id("theme-grid"));
    out.push_back(std::move(shown));
    return out;
}

/// The arrows go from theme to theme, each used at once; Return in the search
/// is its first. False: not a key of the page.
bool theme_key(Key k, Mods m) {
    if (m.ctrl || m.alt || m.super) return false;
    const bool typing = entry_state().id == "theme-find";
    if (!entry_state().id.empty() && !typing) return false;
    const auto all = shelves();
    if (all.empty()) return false;
    if (k == Key::enter && typing) { use_theme(all.front().themes.front()); show_theme(); return true; }
    if ((k == Key::left || k == Key::right) && typing && !g.theme_find.empty()) return false;
    if (k != Key::left && k != Key::right && k != Key::up && k != Key::down) return false;
    std::vector<std::vector<std::size_t>> rows;
    std::size_t row = 0, col = 0;
    bool found = false;
    for (const Shelf& s : all)
        for (std::size_t n = 0; n < s.themes.size(); ++n) {
            if (n % static_cast<std::size_t>(g.theme_cols) == 0) rows.emplace_back();
            if (s.themes[n] == theme_now()) row = rows.size() - 1, col = rows.back().size(), found = true;
            rows.back().push_back(s.themes[n]);
        }
    if (found) {
        if (k == Key::up && row > 0) --row;
        else if (k == Key::down && row + 1 < rows.size()) ++row;
        else if (k == Key::left) { if (col > 0) --col; else if (row > 0) col = rows[--row].size() - 1; }
        else if (k == Key::right) { if (col + 1 < rows[row].size()) ++col; else if (row + 1 < rows.size()) ++row, col = 0; }
        col = std::min(col, rows[row].size() - 1);
    }
    use_theme(rows[row][col]);
    show_theme();
    return true;
}

bool theme_click(std::uint64_t node) {
    if (const int i = which(node, "theme", skins().size()); i >= 0) { entry_state() = {}; use_theme(static_cast<std::size_t>(i)); return true; }
    if (const int i = which(node, "theme-kind", theme_kinds.size() + 1); i >= 0) { g.theme_kind = i; return true; }
    if (node == node_id("theme-do", 0)) {       // one of those shown, not the one in use
        std::vector<std::size_t> from;
        for (const Shelf& s : shelves()) for (const std::size_t i : s.themes) if (i != theme_now()) from.push_back(i);
        static std::minstd_rand dice{std::random_device{}()};
        if (!from.empty()) { use_theme(from[dice() % from.size()]); show_theme(); }
        return true;
    }
    if (node == node_id("theme-do", 1)) {
        if (!g.theme_was.empty()) { use_theme(static_cast<std::size_t>(&find_skin(g.theme_was) - skins().data())); show_theme(); }
        return true;
    }
    return false;
}

constexpr std::pair<const char*, int> color_names[] = {{"Text", COL_FG}, {"Background", COL_BG}, {"Selected text", COL_MARK_FG},
    {"Selection", COL_MARK_BG}, {"Marker line", COL_MARKER}, {"Tab with new data", COL_NEW_DATA}, {"Tab with a new message", COL_NEW_MSG},
    {"Tab with a highlight", COL_HILIGHT}, {"Away user", COL_AWAY}, {"Misspelled word", COL_SPELL}};
std::string color_title(int i) {
    for (const auto& [n, c] : color_names) if (c == i) return n;
    return (i < 16 ? "mIRC color " : "Local color ") + std::to_string(i % 16);
}
std::vector<Node> color_rows(const Ui& u) {
    const auto swatch = [&](int i, float w) {
        const std::size_t at = static_cast<std::size_t>(i);
        // one of your own has a dot; the rest are the theme's
        Node dot = nx_color_get(i) >= 0 ? (box() | size(5, 5) | radius(2.5f) | bg(readable_on(u.L.pal[i]).fade(0.8f))).build() : gap_box(0, 0);
        Node s = (h(node(std::move(dot))) | center | size(w, 22) | radius(u.L.r(5)) | bg(u.L.pal[i])
                  | border(u.hov("swatch", at) ? 1.5f : 1.0f, u.L.ui.fg.fade(u.hov("swatch", at) ? 0.8f : 0.22f))).build();
        s.style().id = node_id("swatch", at);
        s.style().cursor = CursorShape::arrow;
        return s;
    };
    const auto row_of = [&](int from) {
        std::vector<Node> a, b;
        for (int i = 0; i < 8; ++i) { a.push_back(swatch(from + i, 26)); b.push_back(swatch(from + 8 + i, 26)); }
        return (v(h_list(std::move(a), 5), h_list(std::move(b), 5)) | gap(5)).build();
    };
    std::vector<Node> out;
    out.push_back(card_title(u, "Text Colors"));
    out.push_back(form_box(u, nodes(form_row(u, "mIRC colors", "What people send, and what nick names are drawn in", row_of(0)),
                                form_row(u, "Local colors", "What nexchat's own lines use (Text Events)", row_of(16)))));
    out.push_back(card_title(u, "Interface Colors"));
    std::vector<Node> rows;
    for (const auto& [n, c] : color_names) rows.push_back(form_row(u, n, {}, swatch(c, 56)));
    out.push_back(form_box(u, std::move(rows)));
    bool own = false;
    for (int i = 0; i < NX_COLORS; ++i) own |= nx_color_get(i) >= 0;
    out.push_back((v(node(note_row(u, "A dot marks a color of your own. The others change with the theme.",
                                   button(u, "pref-colreset", "Reset all colors", {.sensitive = own})))) | pad(8, 0) | fill_width()).build());
    return out;
}

// ── sounds ──────────────────────────────────────────────────────────────

std::vector<Node> sound_rows(const Ui& u) {
    std::vector<Node> out, rows;
    int set = 0;
    for (int i = 0; i < nx_event_count(); ++i) {
        const char *name = nullptr, *text = nullptr;
        nx_event_get(i, &name, &text);
        const std::string f = nx_sound_get(i);
        set += !f.empty();
        if (g.sounds_set && f.empty()) continue;
        const std::size_t at = static_cast<std::size_t>(i);
        std::vector<Node> c;
        if (!f.empty()) {
            c.push_back(button(u, "pref-play", {}, {.pad_x = 6, .icon = triangle('r', u.L.ui.fg, 14)}, at));
            c.push_back(button(u, "pref-sound", f.substr(f.find_last_of("/\\") + 1), {}, at));
            c.push_back(button(u, "pref-mute", {}, {.flat = true, .pad_x = 5, .icon = cross(u.L.ui.fg, 14)}, at));
        } else c.push_back(button(u, "pref-sound", "Choose\u2026", {.flat = true}, at));
        rows.push_back(card_row(u, name ? name : "", {}, (h_list(std::move(c), 5) | align(Align::center)).build()));
    }
    out.push_back((v(node(note_row(u, "A sound for any event, besides the beeps under Alerts.",
                                   segmented(u, "pref-sset", {"All events", "With a sound (" + std::to_string(set) + ")"}, g.sounds_set)))) | pad(0, 0, 8, 0) | fill_width()).build());
    if (rows.empty()) out.push_back((node(empty_state(u, "No sounds yet", "Choose one under All events.")) | height(160) | fill_width()).build());
    else out.push_back(card(u, std::move(rows)));
    return out;
}

// ── options ─────────────────────────────────────────────────────────────

std::string stamp_now(const std::string& format) {
    if (format.empty()) return {};
    const std::time_t t = std::time(nullptr);
    const std::tm tm = nx::local_time(t);
    char b[128];
    return std::string(b, std::strftime(b, sizeof b, format.c_str(), &tm));
}

/// Alerts, as a table: what happens, by the kind of message.
constexpr std::pair<const char*, const char*> alert_rows[] = {{"Show a notification", "input_balloon"}, {
#ifdef __APPLE__
    "Bounce the Dock icon"
#else
    "Flash the task bar"
#endif
    , "input_flash"}, {"Beep", "input_beep"}};
constexpr std::pair<const char*, const char*> alert_cols[] = {{"Channel", "_chans"}, {"Private", "_priv"}, {"Highlight", "_hilight"}};
bool in_alert_table(const PrefDef& d) { return d.conf.starts_with("input_balloon") || d.conf.starts_with("input_flash") || d.conf.starts_with("input_beep"); }
Node alert_table(const Ui& u) {
    const auto cell = [](Node n) { return (h(node(std::move(n))) | center | width(78)).build(); };
    std::vector<Node> rows, head;
    for (const auto& [name, end] : alert_cols) head.push_back(cell(Node(text_owned(std::string{name}) | font(small_font(u)) | bold | fg(quiet(u)))));
    rows.push_back(form_row(u, u.L.modern() ? "When a message comes" : "", {}, h_list(std::move(head)).build()));
    for (const auto& [name, start] : alert_rows) {
        std::vector<Node> c;
        for (const auto& [kind, end] : alert_cols)
            if (const int i = pref_index(std::string{start} + end); i >= 0)
                c.push_back(cell(check(u, "pref", pref((std::string{start} + end).c_str()) != 0, {}, true, static_cast<std::size_t>(i))));
        rows.push_back(form_row(u, name, {}, h_list(std::move(c)).build()));
    }
    return form_box(u, std::move(rows));
}

Node option(const Ui& u, std::size_t i) {
    const PrefDef& d = *defs()[i].d;
    const std::string c = conf(d);
    std::string help{d.help};
    if (d.unit.starts_with('!')) help = d.unit.substr(1);
    if (d.kind == PrefDef::toggle) return check_row(u, title_of(d), help, "pref", pref(c.c_str()) != 0, true, i, "pref-row");
    const auto row = [&](std::string_view title, std::string_view about, Node control) { return form_row(u, title, about, std::move(control)); };
    if (d.kind == PrefDef::menu) {
        const Menu m = menu_of(d);
        if (side_by_side(m)) return row(title_of(d), help, segmented(u, "pref-seg", m.names, m.at, i * 16));
        return row(title_of(d), help, combo(u, "pref", m.at >= 0 ? m.names[static_cast<std::size_t>(m.at)] : "", true, control_w, i));
    }
    if (c == "text_font" || c == "gui_font") {
        const std::size_t k = c == "gui_font" ? 1 : 0;
        const Font f = font_now(static_cast<int>(k));
        const bool typing = entry_state().is("pref-fsize", k);
        return row(k == 1 ? "Interface font" : "Chat font",
                   k == 1 ? "Menus, lists, tabs and windows. System is your desktop's own."
                          : "What's said, and the input box if it uses the chat's look",
                   (h(node(combo(u, "pref-font", font_label(static_cast<int>(k)), true, control_w - 40, k)),
                      node(number_field(u, "pref-fsize", typing ? g.font_size[k] : std::to_string(f.size), "pt", entry_opts("pref-fsize", k, &g.font_size_xs[k]), k, 92)))
                         | gap(8) | align(Align::center)).build());
    }
    EntryOpts o = entry_opts("pref", i, &g.xs[i], d.kind == PrefDef::password);
    if (is_number(d)) {
        std::string unit{d.unit.starts_with('!') ? "" : d.unit};
        if (unit.ends_with('.')) unit.pop_back();
        Node n = number_field(u, "pref", g.text[i], unit, std::move(o), i, d.max >= 100000 ? 134.0f : 110.0f);
        if (c == "text_zoom")
            n = (h(node(slider(u, "pref-zoom", static_cast<float>(pref("text_zoom") - zoom_min) / (zoom_max - zoom_min), zoom_w)), node(std::move(n))) | gap(12) | align(Align::center)).build();
        return row(title_of(d), help, std::move(n));
    }
    if (c == "stamp_text_format" || c == "stamp_log_format") help = "Now: " + stamp_now(g.text[i]) + "   %H hour, %M minute, %S second, %d day, %b month";
    if (d.kind == PrefDef::file || d.kind == PrefDef::folder) {
        o.placeholder = "Not set";
        Node path = entry(u, "pref", g.text[i], std::move(o), i);
        if (u.L.modern()) path.style().layout.width = px(control_w);
        else path = (h(node(std::move(path)) | grow(1, 1)) | grow(1, 1) | min_size(0, 0)).build();
        return form_row(u, title_of(d), help, (h(node(std::move(path)), node(button(u, "pref-browse", "Choose\u2026", {}, i)))
                                               | gap(6) | align(Align::center)).build(), true);
    }
    return form_row(u, title_of(d), help, (h(node(entry(u, "pref", g.text[i], std::move(o), i)) | grow(1, 1)) | width(control_w)).build(), true);
}

/// Options `take` says, a form for each section.
template <class Take, class Title>
void sections(const Ui& u, std::vector<Node>& out, Take take, Title title) {
    std::vector<Node> rows, notes;
    bool table = false;
    std::string at;
    const auto flush = [&] {
        if (!rows.empty() || table) {
            // "User list", and under it "User List"
            if (!out.empty() || !g.find.empty() || lower(at) != lower(page_name())) out.push_back(card_title(u, at, out.empty()));
            if (table) out.push_back(alert_table(u));
            if (!rows.empty()) out.push_back(form_box(u, std::move(rows)));
        }
        for (Node& n : notes) out.push_back(std::move(n));
        rows.clear();
        notes.clear();
        table = false;
    };
    for (std::size_t i = 0; i < defs().size(); ++i) {
        const Def& x = defs()[i];
        if (!take(x)) continue;
        if (const std::string t = title(x); t != at) { flush(); at = t; }
        if (x.d->kind == PrefDef::header) continue;
        if (x.d->kind == PrefDef::note) notes.push_back((node(Node(small_text(u, x.d->label))) | pad(2, 2, 0, 2) | fill_width()).build());
        else if (in_alert_table(*x.d)) table = true;
        else rows.push_back(option(u, i));
    }
    flush();
}

/// What else a page is about, for the search.
std::string_view page_words(std::string_view name) {
    if (name == "Theme") return "theme dark light skin color colour appearance clearlooks";
    if (name == "Colors") return "color colour palette mirc background foreground marker selection";
    if (name == "Sounds") return "sound beep alert audio wav";
    return {};
}
std::vector<Node> found_rows(const Ui& u) {
    std::vector<Node> out;
    const std::string f = lower(g.find);
    std::vector<Node> go;
    for (std::size_t i = 0; i < pages().size(); ++i)
        if (const std::string& n = pages()[i].name; lower(n).find(f) != std::string::npos || page_words(n).find(f) != std::string_view::npos)
            go.push_back(card_row(u, n, {}, chevron('r', quiet(u), 14), "pref-goto", i));
    if (!go.empty()) { out.push_back(card_title(u, "Pages", true)); out.push_back(card(u, std::move(go))); }
    std::vector<std::size_t> themes;        // two rows of them; the Theme page has a search of its own
    const std::size_t room = 2 * static_cast<std::size_t>(theme_columns(u));
    for (std::size_t i = 0; i < skins().size() && themes.size() < room; ++i) if (lower(skins()[i].name).find(f) != std::string::npos) themes.push_back(i);
    if (!themes.empty()) {
        out.push_back(card_title(u, "Themes", out.empty()));
        for (Node& n : theme_lines(u, themes, theme_columns(u))) out.push_back(std::move(n));
    }
    sections(u, out, [&](const Def& x) {
        return x.d->kind != PrefDef::header && x.d->kind != PrefDef::note
            && (lower(x.d->label).find(f) != std::string::npos || lower(x.d->help).find(f) != std::string::npos || lower(x.section).find(f) != std::string::npos);
    }, [](const Def& x) { return x.page + (x.section.empty() || x.section == x.page ? "" : "  \u203A  " + x.section); });
    if (out.empty()) out.push_back((node(empty_state(u, "Nothing found", "No option has \"" + g.find + "\" in its name or description.")) | height(260) | fill_width()).build());
    return out;
}

void show_page(int i) {
    entry_commit();
    entry_state() = {};
    g.find.clear();
    g.page = i;
    g.scroll.offset.y = 0;
}

}  // namespace

int pref_index(std::string_view name) {
    for (std::size_t i = 0; i < defs().size(); ++i) if (!name.empty() && defs()[i].d->conf == name) return static_cast<int>(i);
    return -1;
}
void prefs_open() { load_text(); }
void prefs_page(std::string_view name) {
    load_text();
    for (std::size_t i = 0; i < pages().size(); ++i) if (pages()[i].name == name) show_page(static_cast<int>(i));
}
void prefs_find(std::string_view text) { g.find = text; g.scroll.offset.y = 0; }

Node prefs_view(const Ui& window) {
    const Look& L = window.L;
    const Chrome& k = L.ui;
    constexpr float page_pad = 22;
    const Ui u = window.in_cards(window.c.size.x - side_w - 1 - 2 * page_pad - L.scrollbar_w());
    std::vector<Node> side;
    const bool classic = !L.modern();       // HexChat's: a framed list of categories, their pages indented
    EntryOpts fo = entry_opts("pref-find", 0, &g.find_xs);
    fo.placeholder = "Search";
    Node find = (node(search_field(u, "pref-find", g.find, std::move(fo))) | margin(0, 0, classic ? 6 : 4, 0) | fill_width()).build();
    if (!classic) side.push_back(std::move(find));
    for (std::size_t i = 0; i < pages().size(); ++i) {
        const Page& p = pages()[i];
        if (!p.group.empty() && classic) side.push_back((h(node(arrow_icon('d', k.text.fade(0.8f), 14)), text_owned(p.group) | font(L.ui_size) | fg(k.text)) | gap(4) | align(Align::center) | pad(0, 6) | height(23)).build());
        else if (!p.group.empty()) side.push_back((h(text_owned(p.group) | font(small_font(u)) | bold | fg(quiet(u, 0.5f))) | pad(i ? 10.0f : 5.0f, 8, 3, 8)).build());
        const bool on = g.find.empty() && static_cast<int>(i) == g.page, hot = u.hov("pref-page", i);
        const float round_ = classic ? 0.0f : L.r(5);
        Node n = (h(text_owned(p.name) | font(L.ui_size) | fg(on && classic ? k.selected_fg : classic ? k.text : k.fg)) | align(Align::center) | pad(0, 10, 0, classic ? 32 : 10) | height(classic ? 23 : 25) | fill_width()
                  | bg(k.fg.fade(hot && !on ? 0.06f : 0.0f)) | radius(round_)).build();
        if (on) n = classic ? (node(paint::selected_row(L, std::move(n), k.selected_bg)) | radius(round_) | clip).build() : paint::current_row(L, std::move(n));
        n.style().id = node_id("pref-page", i);
        n.style().cursor = CursorShape::arrow;
        side.push_back(std::move(n));
    }
    std::vector<Node> rows;
    if (!g.find.empty()) rows = found_rows(u);
    else if (page_name() == "Theme") rows = theme_rows(u);
    else if (page_name() == "Sounds") rows = sound_rows(u);
    else {
        sections(u, rows, [&](const Def& x) { return x.page == page_name(); }, [](const Def& x) { return x.section.empty() ? x.page : x.section; });
        if (page_name() == "Colors") for (Node& n : color_rows(u)) rows.push_back(std::move(n));
    }
    rows.insert(rows.begin(), (h(text_owned(g.find.empty() ? page_name() : std::string{"Search results"}) | font(L.ui_size + 7) | bold | fg(k.fg)) | pad(0, 0, 4, classic ? 0 : 2)).build());
    Node area = (node(v_list(std::move(rows)) | gap(6) | pad(18, page_pad, 24, page_pad) | fill_width()) | scroll(g.scroll) | grow(1, 1) | min_size(0, 0) | clip).build();
    area.style().id = node_id("pref-area");
    u.c.track(g.area, node_id("pref-area"));
    std::vector<Node> right;
    right.push_back(std::move(area));
    if (g.scroll.scrollable_y()) right.push_back(vscrollbar(u, g.scroll, k.fg, k.bg, "pref-sb"));
    if (classic) {
        Node list = frame(u, (v_list(std::move(side)) | pad(2, 0) | fill_both() | bg(k.base)).build());
        return (h(v(node(std::move(find)), node(std::move(list)) | grow(1, 1) | min_size(0, 0) | fill_width()) | align(Align::stretch) | pad(12, 0, 12, 12) | width(side_w),
                  node(h_list(std::move(right)) | align(Align::stretch)) | grow(1, 1) | min_size(0, 0) | align(Align::stretch))
                | align(Align::stretch) | fill_both() | bg(k.bg)).build();
    }
    return (h(node(v_list(std::move(side)) | gap(1) | pad(12, 10) | width(side_w) | bg(L.gtk2() ? k.fg.fade(0.04f) : L.list_bg())) | align(Align::stretch),
              node(vline(L.modern() ? paint::hair(L, 0.1f) : k.borders)),
              node(h_list(std::move(right)) | align(Align::stretch)) | grow(1, 1) | min_size(0, 0) | align(Align::stretch))
            | align(Align::stretch) | fill_both() | bg(k.bg)).build();
}

int prefs_menu_value(std::string_view conf_name, std::string_view choice) {
    for (const Def& x : defs()) {
        if (x.d->kind != PrefDef::menu || x.d->conf != conf_name) continue;
        const Menu m = menu_of(*x.d);
        for (std::size_t j = 0; j < m.names.size(); ++j) if (m.names[j] == choice) return m.values[j];
    }
    return -1;
}

bool prefs_click(const ToolClick& c) {
    const std::uint64_t node = c.node;
    const std::uint64_t win = window_of(Tool::prefs);
    if (const int i = which(node, "pref-page", pages().size()); i >= 0) { show_page(i); return true; }
    if (const int i = which(node, "pref-goto", pages().size()); i >= 0) { show_page(i); return true; }
    if (theme_click(node)) return true;
    if (const int i = which(node, "pref-dark", 3); i >= 0) { nx_core_tui_set("gui_dark", std::to_string(i).c_str()); state().read_prefs(); return true; }
    if (node == node_id("pref-colreset")) {
        confirm("Go back to the theme's colors for everything? The colors you chose are forgotten.", [] { for (int i = 0; i < NX_COLORS; ++i) nx_color_set(i, -1); state().read_prefs(); });
        return true;
    }
    if (const int i = which(node, "swatch", NX_COLORS); i >= 0) { open_color_picker(win, anchor_of(c), i, color_title(i), look_palette()[i]); return true; }
    if (const int i = which(node, "pref-sset", 2); i >= 0) { g.sounds_set = i == 1; g.scroll.offset.y = 0; return true; }
    const std::size_t events = static_cast<std::size_t>(nx_event_count());
    if (const int i = which(node, "pref-play", events); i >= 0) { nx_sound_play(nx_sound_get(i)); return true; }
    if (const int i = which(node, "pref-mute", events); i >= 0) { nx_sound_set(i, ""); return true; }
    if (const int i = which(node, "pref-sound", events); i >= 0) {
        ask_file("Sound file:", nx_sound_get(i), 0, [i](bool ok, const std::string& f) { if (ok && !f.empty()) { nx_sound_set(i, f.c_str()); nx_sound_play(f.c_str()); } });
        return true;
    }
    if (node == node_id("pref-font", 0)) {
        open_font_picker(win, anchor_of(c), 260, font_names(), font_label(), [](int i) {
            const Font was = font_now();
            // HexChat's "Monospace 9" is drawn at 13px, which is 10pt of any other
            if (i == 0) set_font({"Monospace", was.size == 10 ? 9 : was.size});
            else set_font({font_names()[static_cast<std::size_t>(i)], was.family == "Monospace" && was.size == 9 ? 10 : was.size});
        });
        return true;
    }
    if (node == node_id("pref-font", 1)) {
        open_font_picker(win, anchor_of(c), 260, font_names(1), font_label(1), [](int i) {
            const Font was = font_now(1);
            set_font({i == 0 ? std::string{} : font_names(1)[static_cast<std::size_t>(i)], was.size}, 1);
        });
        return true;
    }
    for (const int k : {0, 1})
        for (const bool up : {false, true})
            if (node == spin_arrow("pref-fsize", up, static_cast<std::size_t>(k))) {
                if (entry_state().is("pref-fsize", static_cast<std::size_t>(k))) entry_state() = {};
                Font f = font_now(k);
                f.size = std::clamp(f.size + (up ? 1 : -1), 6, 48);
                // a size for the system's font: the family is named, so the size has something to belong to
                if (k == 1 && f.family.empty()) f.family = system_font_name();
                set_font(f, k);
                return true;
            }
    if (node == node_id("pref-zoom")) { nx_core_prefs_save(); return true; }

    const auto& v = defs();
    if (const int i = std::max(which(node, "pref", v.size()), which(node, "pref-row", v.size())); i >= 0) {
        const PrefDef& d = *v[static_cast<std::size_t>(i)].d;
        const std::string name = conf(d);
        if (d.kind == PrefDef::toggle) { nx_core_pref_set_int(name.c_str(), pref(name.c_str()) == 0); changed(); }
        else if (d.kind == PrefDef::menu) {
            const Menu m = menu_of(d);
            open_drop(win, anchor_of(c), control_w, m.names, m.at >= 0 ? m.names[static_cast<std::size_t>(m.at)] : "",
                      [name, m](int j) { nx_core_pref_set_int(name.c_str(), m.values[static_cast<std::size_t>(j)]); changed(); });
        }
        return true;
    }
    if (const int i = which(node, "pref-browse", v.size()); i >= 0) {
        const PrefDef& d = *v[static_cast<std::size_t>(i)].d;
        ask_file(std::string{title_of(d)} + ":", g.text[static_cast<std::size_t>(i)], d.kind == PrefDef::folder ? NX_FILE_FOLDER : 0, [i, name = conf(d)](bool ok, const std::string& f) {
            if (!ok || f.empty()) return;
            nx_core_pref_set_str(name.c_str(), f.c_str());
            g.text[static_cast<std::size_t>(i)] = f;
            if (entry_state().is("pref", static_cast<std::size_t>(i))) entry_state() = {};
            changed();
        });
        return true;
    }
    for (std::size_t i = 0; i < v.size(); ++i) {
        const PrefDef& d = *v[i].d;
        if (d.kind == PrefDef::menu)
            for (std::size_t j = 0; j < d.choices.size(); ++j)
                if (const Menu m = menu_of(d); j < m.values.size() && node == node_id("pref-seg", i * 16 + j)) {
                    nx_core_pref_set_int(conf(d).c_str(), m.values[j]);
                    changed();
                    return true;
                }
        if (!is_number(d)) continue;
        for (const bool up : {false, true})
            if (node == spin_arrow("pref", up, i)) {
                set_number(i, std::clamp(pref(conf(d).c_str()) + (up ? step_of(d) : -step_of(d)), d.conf == "text_zoom" ? zoom_min : 0, d.max > 0 ? d.max : 1 << 30));
                changed();
                return true;
            }
    }
    return false;
}

bool prefs_slide(std::uint64_t node, Vec2 local) {
    if (node != node_id("pref-zoom")) return false;
    // in tens, as the keys do; written to disk when the button comes up
    const int z = zoom_min + static_cast<int>(std::lround(fraction_at(local.x, zoom_w) * (zoom_max - zoom_min) / 10.0f)) * 10;
    if (z == pref("text_zoom")) return true;
    set_number(static_cast<std::size_t>(pref_index("text_zoom")), z);
    state().read_prefs();
    return true;
}

std::string prefs_find_id() { return g.find.empty() && page_name() == "Theme" && entry_state().id != "pref-find" ? "theme-find" : "pref-find"; }
bool prefs_key(Key k, Mods m) { return g.find.empty() && page_name() == "Theme" && theme_key(k, m); }

ScrollState* prefs_scroll(std::uint64_t node) {
    // whatever is on the page scrolls it
    static constexpr const char* one[] = {"pref-area", "pref-zoom", "pref-font", "pref-colreset", "theme-find", "theme-grid"};
    for (const char* n : one) if (node == node_id(n)) return &g.scroll;
    for (const char* n : {"pref", "pref-row", "pref-browse"}) if (which(node, n, defs().size()) >= 0) return &g.scroll;
    if (which(node, "pref-seg", defs().size() * 16) >= 0 || which(node, "theme", skins().size()) >= 0 || which(node, "theme-kind", theme_kinds.size() + 1) >= 0 || which(node, "theme-do", 2) >= 0 || which(node, "swatch", NX_COLORS) >= 0
        || which(node, "pref-goto", pages().size()) >= 0 || which(node, "pref-dark", 3) >= 0 || which(node, "pref-sset", 2) >= 0
        || node == spin_arrow("pref-fsize", true, 0) || node == spin_arrow("pref-fsize", false, 0) || node == node_id("pref-fsize", 0)
        || node == spin_arrow("pref-fsize", true, 1) || node == spin_arrow("pref-fsize", false, 1) || node == node_id("pref-fsize", 1)
        || node == node_id("pref-font", 0) || node == node_id("pref-font", 1)) return &g.scroll;
    for (const char* n : {"pref-sound", "pref-play", "pref-mute"}) if (which(node, n, static_cast<std::size_t>(nx_event_count())) >= 0) return &g.scroll;
    for (std::size_t i = 0; i < defs().size(); ++i) if (node == spin_arrow("pref", true, i) || node == spin_arrow("pref", false, i)) return &g.scroll;
    return nullptr;
}
ScrollState* prefs_bar(std::uint64_t node, ScrollPart& part) {
    if (const auto p = scroll_part(node, "pref-sb")) { part = *p; return &g.scroll; }
    return nullptr;
}
bool prefs_entry_at(std::uint64_t node, std::string& id, std::size_t& i) {
    for (const char* n : {"pref-find", "theme-find"}) if (node == node_id(n)) { id = n; i = 0; return true; }
    for (const std::size_t k : {std::size_t{0}, std::size_t{1}})
        if (node == node_id("pref-fsize", k)) {
            if (!entry_state().is("pref-fsize", k)) g.font_size[k] = std::to_string(font_now(static_cast<int>(k)).size);
            id = "pref-fsize"; i = k;
            return true;
        }
    for (const auto& [k, t] : g.text) if (node == node_id("pref", k)) { id = "pref"; i = k; return true; }
    return false;
}
std::string* prefs_entry_text(std::string_view id, std::size_t i) {
    if (id == "pref-find") return &g.find;
    if (id == "theme-find") return &g.theme_find;
    if (id == "pref-fsize") return i < 2 ? &g.font_size[i] : nullptr;
    const auto it = g.text.find(i);
    return id == "pref" && it != g.text.end() ? &it->second : nullptr;
}
std::vector<float>* prefs_entry_xs(std::string_view id, std::size_t i) {
    if (id == "pref-find") return &g.find_xs;
    if (id == "theme-find") return &g.theme_find_xs;
    if (id == "pref-fsize") return i < 2 ? &g.font_size_xs[i] : nullptr;
    return id == "pref" && g.text.contains(i) ? &g.xs[i] : nullptr;
}
void prefs_entry_changed(std::string_view id, std::size_t i) {
    if (id == "pref-find" || id == "theme-find") { g.scroll.offset.y = 0; return; }
    if (id == "pref-fsize") {       // a size that makes sense applies; half of one waits
        const int k = i == 1 ? 1 : 0;
        const int n = std::atoi(g.font_size[k].c_str());
        if (Font f = font_now(k); n >= 6 && n <= 48 && n != f.size) {
            f.size = n;
            if (k == 1 && f.family.empty()) f.family = system_font_name();
            set_font(f, k);
        }
        return;
    }
    if (i >= defs().size() || !g.text.contains(i)) return;
    const PrefDef& d = *defs()[i].d;
    const std::string& t = g.text[i];
    if (is_number(d)) {
        int n = 0;
        const auto [end, err] = std::from_chars(t.data(), t.data() + t.size(), n);
        // half-typed or out of range: what was set stands until it makes sense
        if (err != std::errc{} || end != t.data() + t.size() || n < 0 || (d.max > 0 && n > d.max)) return;
        nx_core_pref_set_int(conf(d).c_str(), n);
    } else nx_core_pref_set_str(conf(d).c_str(), t.c_str());
    changed();
}

}  // namespace nx::gui
