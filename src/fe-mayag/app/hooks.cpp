// SPDX-License-Identifier: MIT
// hooks.cpp: what the core tells the GUI (bridge.h's nx_ui_*), into State

#include "state.hpp"

#include "fonts.hpp"
#include "lists.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

namespace nx::gui {

State& state() {
    static State s;
    return s;
}

std::vector<nx_key> State::sorted() const {
    std::vector<nx_key> seen, out;
    for (nx_key k : order)
        if (const nx_key n = bufs.at(k)->net; std::ranges::find(seen, n) == seen.end()) seen.push_back(n);
    for (nx_key n : seen) {
        for (nx_key k : order) if (bufs.at(k)->net == n && bufs.at(k)->kind == ChanKind::server) out.push_back(k);
        const auto from = static_cast<std::ptrdiff_t>(out.size());
        for (nx_key k : order) if (bufs.at(k)->net == n && bufs.at(k)->kind != ChanKind::server) out.push_back(k);
        if (pref("gui_tab_sort") != 0)
            std::stable_sort(out.begin() + from, out.end(), [&](nx_key a, nx_key b) { return strcasecmp(bufs.at(a)->name.c_str(), bufs.at(b)->name.c_str()) < 0; });
    }
    return out;
}

void State::show(nx_key k, bool tell) {
    Buffer* to = buf(k);
    if (to == nullptr) return;
    if (k != cur) {
        SessionView& v = win.sess;
        if (Buffer* from = front()) {
            from->draft = v.input.text;
            from->draft_caret = v.input.caret;
            from->user_scroll = v.user_scroll;
            hide_sending(v.chat);
            v.chat.sending.clear();
            sending_since = {};
            from->chat = std::move(v.chat);
            chat_select::clear(from->chat);
            from->chat.hits.clear();
            from->chat.hit = -1;
            // what you've read ends here: the marker line
            from->chat.marker_after = static_cast<int>(from->chat.lines.size()) - 1;
        }
        cur = k;
        v.chat = std::move(to->chat);
        to->chat = {};
        v.chat.unread = to->unread > 0;
        v.user_scroll = to->user_scroll;
        v.user_sel.clear();
        v.input.text = to->draft;
        v.input.caret = to->draft_caret;
        v.input.sel_anchor = -1;
        v.input.misspelled.clear();
        v.cmd_open = false;
    }
    to->activity = Activity::none;
    to->unread = to->mentions = 0;
    stale = true;
    if (tell) nx_core_focus(k);
}

std::string State::stamp_text(std::time_t t) const {
    const std::tm tm = nx::local_time(t);
    char out[128];
    const std::string& f = prefs.stamp_format;
    return f.empty() || std::strftime(out, sizeof out, f.c_str(), &tm) == 0 ? std::string{} : std::string{out};
}

namespace {

int day_of(std::time_t t) {
    const std::tm tm = nx::local_time(t);
    return tm.tm_year * 366 + tm.tm_yday;
}
std::string day_text(std::time_t t) {
    const std::tm tm = nx::local_time(t), now = nx::local_time(std::time(nullptr));
    char out[64];
    // the year, when it isn't this one
    std::string s = std::strftime(out, sizeof out, tm.tm_year == now.tm_year ? "%A, %e %B" : "%A, %e %B %Y", &tm) == 0 ? std::string{} : std::string{out};
    if (const auto two = s.find("  "); two != std::string::npos) s.erase(two, 1);     // %e pads
    return s;
}
ChatLine make_line(const State& s, std::string text, std::time_t stamp, int kind) {
    using K = ChatLine::Kind;
    ChatLine l;
    l.stamp = s.stamp_text(stamp);
    l.at = stamp;
    l.hilight = (kind & NX_LINE_HILIGHT) != 0;
    l.mine = (kind & NX_LINE_OWN) != 0;
    const bool sides = text.find('\t') != std::string::npos;
    const std::string left = strip_irc(split_tab(text).left);
    l.who = left_nick(left);
    // the log and history come back without a kind: a nick on the left said it
    if ((kind & NX_LINE_ACTION) != 0) l.kind = K::action;
    else if ((kind & NX_LINE_NOTICE) != 0 || (!l.who.empty() && left.find('-' + l.who + '-') != std::string::npos)) l.kind = K::notice;
    else if ((kind & (NX_LINE_MSG | NX_LINE_OWN)) != 0 || !l.who.empty()) l.kind = K::message;
    else if (text.starts_with("\00314\035")) l.kind = K::quote;      // what the next line answers (reply_show)
    else l.kind = sides ? K::event : K::text_only;
    // "alice (host%C23) has joined": HexChat's texts put the line's colour back at
    // the bracket, for a line all in it; here only its * is, so the rest is plain
    if (l.kind == K::event)
        for (const std::string_view back : {"\00323)", "\00324)"})
            if (const auto at = text.find(back); at != std::string::npos) text.replace(at, back.size(), "\017)");
    l.text = std::move(text);
    return l;
}
bool drop(std::vector<std::string>& v, const char* nick) {
    const auto it = std::ranges::find_if(v, [&](const std::string& s) { return strcasecmp(s.c_str(), nick) == 0; });
    if (it == v.end()) return false;
    v.erase(it);
    return true;
}
std::string list(const std::vector<std::string>& v) {
    std::string s;
    const std::size_t shown = std::min<std::size_t>(v.size(), 12);
    for (std::size_t i = 0; i < shown; ++i) s += (i ? ", " : "") + v[i];
    if (v.size() > shown) s += " and " + std::to_string(v.size() - shown) + " more";
    return s;
}
std::size_t cp_to_byte(const std::string& s, int cp) { return nx::kit::ui::cp_offset(s, std::max(cp, 0)); }
int byte_to_cp(const std::string& s, std::size_t b) {
    int n = 0;
    for (std::size_t i = 0; i < b && i < s.size(); ++i) n += (static_cast<unsigned char>(s[i]) & 0xC0) != 0x80;
    return n;
}

}  // namespace

void State::trim(Buffer& b, std::size_t max) {
    ChatState& c = chat(b);
    if (max != 0) max += b.older_kept;
    // in steps, so a busy channel doesn't move every line on every print
    if (max == 0 || c.lines.size() <= max + max / 10) return;
    const std::size_t n = c.lines.size() - max;
    b.older_none = false;       // it can be asked for again
    c.lines.erase(c.lines.begin(), c.lines.begin() + static_cast<std::ptrdiff_t>(n));
    b.stamps.erase(b.stamps.begin(), b.stamps.begin() + static_cast<std::ptrdiff_t>(n));
    const int d = static_cast<int>(n);
    c.shifted -= d;
    if (c.marker_after >= 0) c.marker_after = std::max(-1, c.marker_after - d);
    if (c.sel_anchor >= 0) {
        c.sel_anchor -= d;
        c.sel_end -= d;
        if (c.sel_anchor < 0 || c.sel_end < 0) chat_select::clear(c);
    }
}

void State::hide_sending(ChatState& c) {
    if (c.ghosts == 0) return;
    c.lines.resize(c.lines.size() - static_cast<std::size_t>(std::exchange(c.ghosts, 0)));
    if (const int n = static_cast<int>(c.lines.size()); c.sel_anchor >= n || c.sel_end >= n) chat_select::clear(c);
    c.rev = ++lines_rev;
}

void State::show_sending() {
    Buffer* b = front();
    if (b == nullptr) return;
    ChatState& c = chat(*b);
    int queued = 0;
    const int waiting = nx_core_sending(cur, &queued);
    if (waiting == 0 && queued == 0) { sending_since = {}; c.sending.clear(); }
    else if (sending_since.time_since_epoch().count() == 0) sending_since = std::chrono::steady_clock::now();
    if (waiting == 0 && queued == 0 && c.ghosts == 0 && c.queued == 0) return;
    const bool stuck = !c.scroll.scrollable_y() || c.scroll.at_bottom();
    hide_sending(c);
    c.queued = queued;
    // the name as it was last shown
    std::string left = "\00320" + nets[b->net].nick + "\017";
    int held = waiting == 0 ? queued : 0;       // shown already: the last ones that are yours
    for (auto it = c.lines.rbegin(); it != c.lines.rend(); ++it) {
        if (!it->mine || it->kind != ChatLine::message) { if (held == 0 && it - c.lines.rbegin() > 300) break; continue; }
        if (it == c.lines.rbegin() || left.starts_with("\00320")) left = split_tab(it->text).left;
        it->sending = held > 0;
        if (held > 0) --held;
    }
    for (int i = 0; i < waiting; ++i) {
        const char* text = nx_core_sending_text(cur, i);
        ChatLine l = make_line(*this, left + '\t' + (text ? text : ""), std::time(nullptr), NX_LINE_OWN);
        l.sending = true;
        c.lines.push_back(std::move(l));
        ++c.ghosts;
    }
    c.rev = ++lines_rev;
    if (stuck) c.scroll.offset.y = 1.0e9f;
}

void State::print(Buffer& b, std::string text, std::time_t stamp, int kind) {
    ChatState& c = chat(b);
    hide_sending(c);
    const bool stuck = c.lines.empty() || !c.scroll.scrollable_y() || c.scroll.at_bottom();
    if (pref("text_day_sep") != 0) {
        const int d = day_of(stamp);
        if (b.last_day >= 0 && d != b.last_day) {
            c.lines.push_back(ChatLine{.text = day_text(stamp), .day = true});
            b.stamps.push_back(stamp);
        }
        b.last_day = d;
    }
    c.lines.push_back(make_line(*this, std::move(text), stamp, kind));
    b.stamps.push_back(stamp);
    c.rev = ++lines_rev;
    if (!focused && b.key == cur && (kind & (NX_LINE_MSG | NX_LINE_ACTION | NX_LINE_NOTICE)) != 0 && (kind & NX_LINE_OWN) == 0) {
        ++b.missed;
        b.missed_mentions += (kind & NX_LINE_HILIGHT) != 0 || b.kind == ChanKind::dialog;
    }
    // said while you're in another program: the new begins here
    if (!focused && b.key == cur && !b.marked && c.lines.back().kind != ChatLine::event && (kind & NX_LINE_OWN) == 0) {
        b.marked = true;
        c.marker_after = static_cast<int>(c.lines.size()) - 2;
        c.unread = true;
    }
    if (stuck) { c.scroll.offset.y = 1.0e9f; b.older_kept = 0; }     // done with what was loaded above
    else ++c.new_lines;
    trim(b, static_cast<std::size_t>(std::max(pref("text_max_lines"), 0)));
    stale = true;
}

void State::read_prefs() {
    Prefs& p = prefs;
    // A tree can't lie across the window and stored as one at the top or
    // bottom it was drawn as tabs: View > Channel Switcher > Tree did nothing
    // there. What was just chosen wins, as in HexChat: Tree takes the switcher
    // to the left, Top or Bottom makes it tabs, and Tabs for one at the side
    // puts them along the bottom. Starting, the place is what was seen.
    {
        static bool read_before = false;
        int layout = pref("gui_tab_layout"), pos = pref("gui_tab_pos");
        const bool flat = pos == 5 || pos == 6, turned = read_before && layout != p.tab_layout;
        if (layout == 2 && flat) {
            if (turned) nx_core_pref_set_int("gui_tab_pos", pos = pos == 5 ? 1 : 2);
            else nx_core_pref_set_int("gui_tab_layout", layout = 0);
        } else if (layout == 0 && turned && pos >= 1 && pos <= 4) {
            nx_core_pref_set_int("gui_tab_pos", pos = 6);
        }
        read_before = true;
        p.tab_layout = layout;
        p.tab_pos = pos;
    }
    p.ulist_pos = pref("gui_ulist_pos");
    p.ulist_hide = pref("gui_ulist_hide") != 0;
    p.ulist_buttons = pref("gui_ulist_buttons") != 0;
    p.ulist_count = pref("gui_ulist_count") != 0;
    p.ulist_icons = pref("gui_ulist_icons") != 0;
    p.ulist_color = pref("gui_ulist_color") != 0;
    p.ulist_style = pref("gui_ulist_style") != 0;
    p.list_chat_font = pref("gui_ulist_chatfont") != 0;
    p.ulist_hosts = pref("gui_ulist_show_hosts") != 0;
    p.input_style = pref("gui_input_style") != 0;
    p.input_nick = pref("gui_input_nick") != 0;
    p.input_icon = pref("gui_input_icon") != 0;
    p.topicbar = pref("gui_topicbar") != 0;
    p.mode_buttons = pref("gui_mode_buttons") != 0;
    p.lagometer = pref("gui_lagometer");
    p.throttlemeter = pref("gui_throttlemeter");
    p.tab_icons = pref("gui_tab_icons") != 0;
    p.tab_dots = pref("gui_tab_dots") != 0;
    p.tab_small = pref("gui_tab_small");
    p.tab_trunc = pref("gui_tab_trunc");
    p.tab_unread = pref("gui_tab_unread") != 0;
    p.compact = pref("gui_compact") != 0;
    p.stamp = pref("stamp_text") != 0;
    p.stamp_format = pref_str("stamp_text_format");
    p.indent = pref("text_indent") != 0;
    p.show_sep = pref("text_show_sep") != 0;
    p.thin_sep = pref("text_thin_sep") != 0;
    p.show_marker = pref("text_show_marker") != 0;
    p.color_nicks = pref("text_color_nicks") != 0;
    p.jump_button = pref("gui_jump_button") != 0;
    // 128 and 100 are the core's defaults: too narrow for a name and its count, and for "3 ops, 16 total"
    if (const int w = pref("gui_pane_left_size"); w > 40) p.pane_left = w == 128 ? 156.0f : static_cast<float>(w);
    if (const int w = pref("gui_pane_right_size"); w > 40) p.pane_right = w == 100 ? 140.0f : static_cast<float>(w);
    p.group = pref("text_group") != 0;
    MenuState& m = win.menu;
    m.menubar = pref("gui_hide_menu") == 0;
    m.topicbar = p.topicbar;
    m.userlist = !p.ulist_hide;
    m.ulist_buttons = p.ulist_buttons;
    m.mode_buttons = p.mode_buttons;
    m.tree = p.tab_layout == 2;
    m.meters = p.lagometer;
    m.usermenu = pref("gui_usermenu") != 0;
    m.hide_version = pref("irc_hide_version") != 0;
    p.caret_blink = pref("gui_input_blink") != 0;
    // line, thick bar, block, underline, hollow box -> block 0, bar 1, underline 2
    static constexpr int shapes[] = {1, 1, 0, 2, 0};
    p.caret_shape = shapes[std::clamp(pref("gui_input_cursor"), 0, 4)];
    // "Monospace 9": the family, then the size in points
    const std::string font = pref_str("text_font");
    const auto sp = font.rfind(' ');
    const float pt = sp == std::string::npos ? 0.0f : static_cast<float>(std::atof(font.c_str() + sp + 1));
    const std::string family = pt > 0 ? font.substr(0, sp) : font;
    const bool ours = family.empty() || family == "Monospace";
    (void)nx::kit::app::use_chat_font(ours ? "" : family);
    const int zoom = std::clamp(pref("text_zoom"), 50, 300);
    p.text_size = std::round((ours && pt == 9.0f ? 13.0f : pt > 0 ? pt * 4.0f / 3.0f : 13.0f) * static_cast<float>(zoom) / 100.0f);
    // the window's own font, "Inter 10". None chosen: the desktop's (asked
    // once), and where that names none we have, what mayag takes for the platform
    {
        using nx::kit::app::NamedFont;
        const NamedFont want = nx::kit::app::parse_font(pref_str("gui_font"));
        std::string ui = nx::kit::app::installed_family(want.family);
        float ui_pt = want.pt;
        if (ui.empty()) {
            static const NamedFont sys = [] {
                for (int n = 0;; ++n) {
                    const char* c = nx_system_font(n);
                    if (c == nullptr) return NamedFont{};
                    NamedFont f = nx::kit::app::parse_font(c);
                    f.family = nx::kit::app::installed_family(f.family);
                    if (!f.family.empty()) return f;
                }
            }();
            ui = sys.family;
            if (ui_pt <= 0) ui_pt = std::clamp(sys.pt, 0.0f, 12.0f);       // its size comes with it (a huge one is the desktop's scaling, not ours)
        }
        (void)nx::kit::app::use_ui_font(ui);
        p.ui_size = ui_pt > 0 ? std::clamp(std::round(ui_pt * 4.0f / 3.0f), 9.0f, 40.0f) : 0.0f;
    }
    if (const char* t = nx_core_tui_get("gui_theme"); t && *t) theme = t;
    const char* d = nx_core_tui_get("gui_dark");
    dark = d && *d == '1' ? false : d && *d == '2' ? true : system_dark;
    prefs_seen = nx_core_prefs_version();
    ++look_rev;
    stale = true;
}

void State::sync() {
    if (prefs_seen != nx_core_prefs_version()) read_prefs();
    if (!stale) return;
    stale = false;
    show_sending();
    rows = sorted();
    win.chans.clear();
    win.current = -1;
    int server_row = -1;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const Buffer& b = *bufs.at(rows[i]);
        const bool server = b.kind == ChanKind::server;
        if (server) server_row = static_cast<int>(i);
        const bool under = !server && server_row >= 0 && bufs.at(rows[static_cast<std::size_t>(server_row)])->net == b.net;
        // a bouncer's networks are called "bouncer/network": beside the bouncer itself, the network says it all
        std::string name = b.name;
        if (server)
            for (const nx_key k : rows) {
                const Buffer& o = *bufs.at(k);
                const std::string base = o.name + '/';
                if (o.kind == ChanKind::server && base.size() > 1 && b.name.size() > base.size() && b.name.starts_with(base))
                    name = b.name.substr(base.size());
            }
        win.chans.push_back({.name = std::move(name), .kind = b.kind, .parent = under ? server_row : -1, .activity = b.activity,
                             .unread = b.unread, .mentions = b.mentions, .collapsed = b.collapsed});
        if (rows[i] == cur) win.current = static_cast<int>(i);
    }
    Buffer* b = front();
    if (b == nullptr) return;
    SessionView& v = win.sess;
    v.type = b->kind == ChanKind::server ? SessionView::server : b->kind == ChanKind::dialog ? SessionView::dialog : SessionView::channel;
    v.topic = pref("text_stripcolor_topic") != 0 ? strip_irc(b->topic) : b->topic;
    v.modes = b->modes;
    // thousands of names: copied when they changed, not for every line that comes
    if (std::exchange(users_shown, b->users_rev) != b->users_rev) {
        // who's selected stays so, wherever they are now
        std::vector<std::string> chosen;
        for (const int i : v.user_sel)
            if (i >= 0 && i < static_cast<int>(v.users.size())) chosen.push_back(v.users[static_cast<std::size_t>(i)].nick);
        v.user_sel.clear();
        v.users = b->users;
        for (std::size_t i = 0; !chosen.empty() && i < v.users.size(); ++i)
            if (std::ranges::contains(chosen, v.users[i].nick)) v.user_sel.push_back(static_cast<int>(i));
        // ...and their names as the chat looks them up
        v.chat.nicks.clear();
        for (const User& u : v.users) {
            std::string low = u.nick;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            v.chat.nicks.push_back(std::move(low));
        }
        std::ranges::sort(v.chat.nicks);
        v.chat.nicks_rev = b->users_rev;
    }
    std::erase_if(v.user_sel, [&](int i) { return i >= static_cast<int>(v.users.size()); });
    v.chat.plain = v.type == SessionView::server;
    v.chat.loading_older = b->older_asked;
    v.input.typing = b->typing;
    v.mode_state = {};
    v.mode_state.n = v.mode_state.t = false;
    for (const char ch : b->modes.substr(0, b->modes.find(' '))) {
        if (ch == 'c') v.mode_state.c = true;
        if (ch == 'n') v.mode_state.n = true;
        if (ch == 't') v.mode_state.t = true;
        if (ch == 'i') v.mode_state.i = true;
        if (ch == 'm') v.mode_state.m = true;
    }
    v.reply_open = false;
    if (!b->reply_to.empty()) {
        const char* l = nx_core_reply_lookup(cur, b->reply_to.c_str());
        const std::string who = l ? l : "";
        const auto tab = who.find('\t');
        v.reply_open = true;
        v.reply_nick = who.substr(0, tab);
        v.reply_quote = tab == std::string::npos ? "" : who.substr(tab + 1);
    }
    v.network.clear();
    v.input.nick.clear();
    v.input.prefix = Prefix::none;
    if (const Network* n = net_of(*b)) {
        v.network = n->name;
        v.input.nick = n->nick;
        v.input.away = n->away;
        v.lag = n->lag < 0 ? 0.0f : static_cast<float>(n->lag);
        win.menu.away = n->away;
        win.menu.connected = n->connected;
        for (const User& u : v.users) if (u.nick == n->nick) v.input.prefix = u.prefix;
    }
}

// Inside the namespace, so State and friends win over mayag's own names;
// extern "C" makes them the functions bridge.h declares all the same.
extern "C" {

// every update redraws; what the core changes, it changes inside one

// ── buffers ─────────────────────────────────────────────────────────────
void nx_ui_buffer_new(nx_key k, nx_key net, int kind, const char* name, int focus) {
    State& s = state();
    auto b = std::make_unique<Buffer>();
    b->key = k;
    b->net = net;
    b->kind = kind == NX_BUF_SERVER ? ChanKind::server : kind == NX_BUF_QUERY ? ChanKind::dialog
            : kind == NX_BUF_CHANNEL ? ChanKind::channel : ChanKind::util;
    b->name = name ? name : "";
    b->chat.scroll.offset.y = 1.0e9f;
    s.bufs[k] = std::move(b);
    s.order.push_back(k);
    s.nets.try_emplace(net);
    if (focus || s.cur == 0) s.show(k, false);
    s.stale = true;
}
void nx_ui_buffer_free(nx_key k) {
    State& s = state();
    if (s.buf(k) == nullptr) return;
    const auto o = s.sorted();
    const auto it = std::ranges::find(o, k);
    const nx_key next = it + 1 != o.end() ? *(it + 1) : it != o.begin() ? *(it - 1) : 0;
    if (s.cur == k) {
        s.cur = 0;   // before show(): nothing of it is kept
        s.win.sess = {};
        s.users_shown = 0;
    }
    s.bufs.erase(k);
    std::erase(s.order, k);
    if (s.cur == 0 && next != 0) s.show(next, true);
    s.stale = true;
}
void nx_ui_buffer_rename(nx_key k, const char* name) {
    if (Buffer* b = state().buf(k)) { b->name = name ? name : ""; state().stale = true; }
}
void nx_ui_buffer_focus(nx_key k) { if (state().cur != k) state().show(k, false); }
void nx_ui_buffer_activity(nx_key k, int a) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr) return;
    const Activity to = a == NX_ACT_HILIGHT ? Activity::highlight : a == NX_ACT_MSG ? Activity::message
                      : a == NX_ACT_DATA ? Activity::data : Activity::none;
    if (k == s.cur || to == Activity::none) { b->activity = Activity::none; b->unread = b->mentions = 0; }
    else {
        if (to >= Activity::message) ++b->unread;
        if (to == Activity::highlight) ++b->mentions;
        b->activity = std::max(b->activity, to);
    }
    s.stale = true;
}
void nx_ui_buffer_joined(nx_key k, int joined) { if (Buffer* b = state().buf(k)) { b->joined = joined != 0; state().stale = true; } }
void nx_ui_buffer_topic(nx_key k, const char* t) { if (Buffer* b = state().buf(k)) { b->topic = t ? t : ""; state().stale = true; } }
void nx_ui_buffer_modes(nx_key k, const char* m) { if (Buffer* b = state().buf(k)) { b->modes = m ? m : ""; state().stale = true; } }
void nx_ui_buffer_typing(nx_key k, const char* t) { if (Buffer* b = state().buf(k)) { b->typing = t ? t : ""; state().stale = true; } }

// ── text ────────────────────────────────────────────────────────────────
void nx_ui_print(nx_key k, const char* text, time_t stamp, int kind) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr) return;
    s.print(*b, text ? text : "", stamp, kind);
    b->joinpart.open = std::exchange(b->joinpart.pending, false);
}
void nx_ui_sending(nx_key k) { if (k == state().cur) state().stale = true; }
void nx_ui_clear(nx_key k, int lines) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr) return;
    ChatState& c = s.chat(*b);
    s.hide_sending(c);
    const std::size_t have = c.lines.size();
    // as HexChat's /clear: 0 all, n the oldest n, -n the newest n
    const std::size_t n = lines == 0 ? have : std::min(have, static_cast<std::size_t>(std::abs(lines)));
    const auto d = static_cast<std::ptrdiff_t>(n);
    c.rev = ++s.lines_rev;
    if (lines >= 0) c.shifted -= static_cast<int>(n);
    if (lines < 0) {
        c.lines.erase(c.lines.end() - d, c.lines.end());
        b->stamps.erase(b->stamps.end() - d, b->stamps.end());
    } else {
        c.lines.erase(c.lines.begin(), c.lines.begin() + d);
        b->stamps.erase(b->stamps.begin(), b->stamps.begin() + d);
    }
    c.marker_after = -1;
    c.new_lines = 0;
    b->older_kept = std::min(b->older_kept, c.lines.size());
    chat_select::clear(c);
    c.scroll.offset.y = 1.0e9f;
    b->joinpart = {};
    s.stale = true;
}
void nx_ui_print_older(nx_key k, const char* text, time_t stamp, int kind) {
    if (Buffer* b = state().buf(k)) b->older.push_back({text ? text : "", stamp, kind});
}
void nx_ui_older_done(nx_key k, int n) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr) return;
    b->older_asked = false;
    s.stale = true;
    if (n <= 0 || b->older.empty()) { b->older_none = n >= 0; b->older.clear(); return; }
    ChatState& c = s.chat(*b);
    s.hide_sending(c);
    std::vector<ChatLine> lines;
    std::vector<std::time_t> stamps;
    const auto day_line = [&](std::time_t at) {
        if (pref("text_day_sep") == 0) return;
        lines.push_back(ChatLine{.text = day_text(at), .day = true});
        stamps.push_back(at);
    };
    int day = day_of(std::time(nullptr));       // the top line says its day, unless it's today
    for (Buffer::Older& o : b->older) {
        if (const int d = day_of(o.stamp); d != std::exchange(day, d)) day_line(o.stamp);
        lines.push_back(make_line(s, std::move(o.text), o.stamp, o.kind));
        stamps.push_back(o.stamp);
    }
    b->older.clear();
    b->older_kept += lines.size();
    int d = static_cast<int>(lines.size());
    if (c.lines.empty()) b->last_day = day;
    else if (day_of(b->stamps.front()) != day) {
        // what was on top began a day without saying so
        if (!c.lines.front().day) { day_line(b->stamps.front()); d = static_cast<int>(lines.size()); }
    } else if (c.lines.front().day) {
        // said above now
        c.lines.erase(c.lines.begin());
        b->stamps.erase(b->stamps.begin());
        --d;
    }
    c.shifted += d;         // the reader keeps their place
    c.rev = ++s.lines_rev;
    c.lines.insert(c.lines.begin(), std::make_move_iterator(lines.begin()), std::make_move_iterator(lines.end()));
    b->stamps.insert(b->stamps.begin(), stamps.begin(), stamps.end());
    if (c.marker_after >= 0) c.marker_after += d;
    if (c.sel_anchor >= 0) c.sel_anchor += d;
    if (c.sel_end >= 0) c.sel_end += d;
}
int nx_ui_line_count(nx_key k) {
    Buffer* b = state().buf(k);
    return b ? static_cast<int>(b->stamps.size()) : 0;
}
const char* nx_ui_line_get(nx_key k, int i, time_t* stamp) {
    Buffer* b = state().buf(k);
    if (b == nullptr || i < 0 || i >= nx_ui_line_count(k)) return nullptr;
    const ChatLine& l = state().chat(*b).lines[static_cast<std::size_t>(i)];
    if (stamp) *stamp = b->stamps[static_cast<std::size_t>(i)];
    return l.day ? "" : l.text.c_str();
}
// Joins, parts and quits in a row become one line; the first prints as itself.
int nx_ui_joinpart(nx_key k, int kind, const char* nick, time_t stamp) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr || nick == nullptr || *nick == 0) return 0;
    auto& jp = b->joinpart;
    const bool run = jp.open;
    if (!run) jp = {};
    if (kind == 0) { drop(jp.left, nick); drop(jp.joined, nick); jp.joined.emplace_back(nick); }
    else if (!drop(jp.joined, nick)) { drop(jp.left, nick); jp.left.emplace_back(nick); }
    if (!run) { jp.pending = true; return 0; }
    std::string t = "*\t";
    if (!jp.joined.empty()) t += "\00303\u2192\017 " + list(jp.joined) + " joined";
    if (!jp.left.empty()) t += std::string(jp.joined.empty() ? "" : " \00314\u00b7\017 ") + "\00305\u2190\017 " + list(jp.left) + " left";
    if (jp.joined.empty() && jp.left.empty()) t += std::string("\00314") + nick + " came and went";
    ChatState& c = s.chat(*b);
    s.hide_sending(c);
    if (!c.lines.empty()) {
        c.lines.back() = make_line(s, std::move(t), stamp, 0);
        c.rev = ++s.lines_rev;
        b->stamps.back() = stamp;
    }
    s.stale = true;
    return 1;
}
// what people put on a message (+draft/react): after its text, quieter
int nx_ui_react(nx_key k, const char* who, const char* text, const char* summary) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr || who == nullptr || text == nullptr) return 0;
    ChatState& c = s.chat(*b);
    const std::string_view on = summary != nullptr ? summary : "";
    for (std::size_t i = c.lines.size(); i-- > 0;) {
        ChatLine& l = c.lines[i];
        if (l.kind != ChatLine::message || l.sending || l.who != who) continue;
        if (strip_irc(split_tab(l.said()).right) != text) continue;
        if (l.react_at != std::string::npos) l.text.resize(std::min(l.react_at, l.text.size()));
        l.react_at = std::string::npos;
        if (!on.empty()) {
            l.react_at = l.text.size();
            l.text += "\x0f   \x03" "14\x02\x02" + std::string{on} + "\x0f";
        }
        l.is = {};      // it's measured again
        c.rev = ++s.lines_rev;
        s.stale = true;
        return 1;
    }
    return 0;
}
void nx_ui_reply_pick(nx_key k, const char* msgid) {
    State& s = state();
    Buffer* b = s.buf(k);
    if (b == nullptr) return;
    const char* id = msgid;
    const char* line = nullptr;
    if (id == nullptr || *id == 0) {   // /reply alone: the newest message there is to answer
        if (!nx_core_reply_recent(k, 0, &id, &line)) return;
    }
    b->reply_to = id ? id : "";
    s.stale = true;
}

// ── the input box, for scripts ────────────────────────────────────────
const char* nx_ui_input_get(nx_key k) {
    State& s = state();
    if (k == s.cur) return s.win.sess.input.text.c_str();
    Buffer* b = s.buf(k);
    return b ? b->draft.c_str() : "";
}
int nx_ui_input_cursor(nx_key k) {
    State& s = state();
    if (k == s.cur) return byte_to_cp(s.win.sess.input.text, static_cast<std::size_t>(s.win.sess.input.caret_at()));
    Buffer* b = s.buf(k);
    return b ? byte_to_cp(b->draft, b->draft_caret < 0 ? b->draft.size() : static_cast<std::size_t>(b->draft_caret)) : 0;
}
void nx_ui_input_set(nx_key k, const char* text) {
    State& s = state();
    if (k == s.cur) {
        InputState& in = s.win.sess.input;
        edit::clear(in);
        in.text = text ? text : "";
    } else if (Buffer* b = s.buf(k)) {
        b->draft = text ? text : "";
        b->draft_caret = -1;
    }
}
void nx_ui_input_set_cursor(nx_key k, int delta, int pos) {
    State& s = state();
    const int at = std::max(0, pos + (delta ? nx_ui_input_cursor(k) : 0));
    if (k == s.cur) {
        InputState& in = s.win.sess.input;
        in.sel_anchor = -1;
        edit::set_caret(in, static_cast<int>(cp_to_byte(in.text, at)));
    } else if (Buffer* b = s.buf(k)) b->draft_caret = static_cast<int>(cp_to_byte(b->draft, at));
}

// ── the user list ───────────────────────────────────────────────────────
void nx_ui_users_clear(nx_key k) { if (Buffer* b = state().buf(k)) { b->users.clear(); b->users_rev = ++state().users_rev; b->total = b->ops = 0; state().stale = true; } }
void nx_ui_user_set(nx_key k, const char* nick, char prefix, int flags, int, int pos, const char* display) {
    Buffer* b = state().buf(k);
    if (b == nullptr) return;
    User u{.nick = nick ? nick : "", .prefix = prefix_of(prefix), .away = (flags & NX_USER_AWAY) != 0, .host = {}, .bot = (flags & NX_USER_BOT) != 0,
           .display = display ? display : ""};
    if (pos >= 0 && static_cast<std::size_t>(pos) <= b->users.size()) b->users.insert(b->users.begin() + pos, std::move(u));
    else b->users.push_back(std::move(u));
    b->users_rev = ++state().users_rev;
    state().stale = true;
}
void nx_ui_user_remove(nx_key k, const char* nick) {
    if (Buffer* b = state().buf(k)) { std::erase_if(b->users, [&](const User& u) { return u.nick == nick; }); b->users_rev = ++state().users_rev; state().stale = true; }
}
void nx_ui_users_count(nx_key k, int total, int ops) { if (Buffer* b = state().buf(k)) { b->total = total; b->ops = ops; state().stale = true; } }

// ── networks ────────────────────────────────────────────────────────────
void nx_ui_network_new(nx_key n, const char* name) { state().nets[n].name = name ? name : ""; state().stale = true; }
void nx_ui_network_free(nx_key n) { state().nets.erase(n); state().raw.erase(n); state().stale = true; }
void nx_ui_network_name(nx_key n, const char* name) { state().nets[n].name = name ? name : ""; state().stale = true; }
void nx_ui_network_nick(nx_key n, const char* nick) { state().nets[n].nick = nick ? nick : ""; state().stale = true; }
void nx_ui_network_state(nx_key n, int connected, int connecting) {
    state().nets[n].connected = connected != 0;
    state().nets[n].connecting = connecting != 0;
    state().stale = true;
}
void nx_ui_network_lag(nx_key n, double s) { state().nets[n].lag = s; state().stale = true; }
void nx_ui_network_away(nx_key n, int away) { state().nets[n].away = away != 0; state().stale = true; }

// ── questions ───────────────────────────────────────────────────────────
void nx_ui_message(const char* text, int) {
    State& s = state();
    s.notes.emplace_back(text ? text : "");
    s.questions.push_back({.kind = Question::message, .text = strip_irc(text ? text : "")});
}
void nx_ui_prompt(const char* title, const char* initial, nx_str_done done, void* ud) {
    state().questions.push_back({.kind = Question::line, .text = title ? title : "", .value = initial ? initial : "", .on_line = done, .ud = ud});
}
void nx_ui_confirm(const char* message, nx_yes_done done, void* ud) {
    state().questions.push_back({.kind = Question::yes_no, .text = message ? message : "", .on_yes = done, .ud = ud});
}
int nx_ui_focused(void) { return state().focused ? 1 : 0; }

// ── the other windows (windows.cpp fills in what each shows) ────────────
void nx_ui_menus_changed(void) { state().menus_stale = true; }
void nx_ui_open_network_list(void) { state().open_netlist = true; }
void nx_ui_lists_changed(void) { ++state().lists_rev; }
void nx_ui_dcc_changed(void) { ++state().dcc_rev; }
void nx_ui_url_added(void) { ++state().urls_rev; }
void nx_ui_mentions_changed(void) { ++state().mentions_rev; }
void nx_ui_plugins_changed(void) { ++state().plugins_rev; }
void nx_ui_rawlog(nx_key net, const char* line, int outbound) {
    auto& log = state().raw[net];
    ++state().raw_rev;
    log.push_back({line ? line : "", outbound != 0});
    if (log.size() > 2000) log.pop_front();
}
void nx_ui_bouncer_changed(void) { state().stale = true; }
void nx_ui_open_bouncer(int from) { state().open_bouncer = true; state().bouncer_from = from; }

}  // extern "C"

}  // namespace nx::gui
