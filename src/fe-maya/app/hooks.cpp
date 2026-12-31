// SPDX-License-Identifier: MIT
// hooks.cpp: what the core tells the UI (bridge.h's nx_ui_*)

#include "ui.hpp"

#include <algorithm>

namespace nx::tui {

static ChanKind kind_of(int k) {
    switch (k) {
    case NX_BUF_SERVER: return ChanKind::Server;
    case NX_BUF_CHANNEL: return ChanKind::Channel;
    case NX_BUF_QUERY: return ChanKind::Query;
    default: return ChanKind::Other;
    }
}

// NX_LINE_* as the chat has it
static ChatLine::Kind line_kind_of(int kind) {
    using K = ChatLine::Kind;
    return kind & NX_LINE_ACTION ? K::Action
         : kind & NX_LINE_OWN    ? K::Own
         : kind & NX_LINE_MSG    ? K::Message
         : kind & NX_LINE_NOTICE ? K::Notice : K::Status;
}

// text_max_lines: 0 keeps everything, as in the window
std::size_t max_lines() {
    const int n = nx_core_pref_int("text_max_lines");
    return n <= 0 ? 0 : static_cast<std::size_t>(std::max(100, n));
}

}  // namespace nx::tui

using namespace nx::tui;

extern "C" {


void nx_ui_buffer_new(nx_key k, nx_key net, int kind, const char* name, int focus) {
    Ui& u = ui();
    auto b = std::make_unique<Buffer>();
    b->key = k; b->net = net; b->kind = kind_of(kind); b->name = name ? name : "";
    b->chat.set_max_lines(max_lines());
    u.bufs[k] = std::move(b);
    u.buf_order.push_back(k);
    if (!u.nets.count(net)) { u.nets[net] = {}; u.net_order.push_back(net); }
    if (focus || !u.cur) u.switch_to(k, false);
    u.sync_tree();
    u.dirty = true;
}

void nx_ui_buffer_free(nx_key k) {
    Ui& u = ui();
    if (u.tools.is_open(Tools::Kind::Bans) && u.tools.ban_buf() == k) u.tools.close();
    if (!u.bufs.count(k)) return;
    auto o = u.ordered();
    auto it = std::find(o.begin(), o.end(), k);
    nx_key next = 0;
    if (it != o.end()) {
        if (it + 1 != o.end()) next = *(it + 1);
        else if (it != o.begin()) next = *(it - 1);
    }
    u.bufs.erase(k);
    u.buf_order.erase(std::remove(u.buf_order.begin(), u.buf_order.end(), k), u.buf_order.end());
    if (u.cur == k) { u.cur = 0; if (next) u.switch_to(next); }
    u.sync_tree();
    u.dirty = true;
}

void nx_ui_buffer_rename(nx_key k, const char* name) {
    if (Buffer* b = ui().buf(k)) { b->name = name ? name : ""; ui().sync_tree(); ui().dirty = true; }
}

void nx_ui_buffer_focus(nx_key k) {
    if (ui().cur != k) ui().switch_to(k, false);
}

void nx_ui_buffer_activity(nx_key k, int a) {
    Ui& u = ui();
    Buffer* b = u.buf(k);
    if (!b) return;
    const Activity na = a == NX_ACT_HILIGHT ? Activity::Hilight : a == NX_ACT_MSG ? Activity::Message
                      : a == NX_ACT_DATA ? Activity::Data : Activity::None;
    if (k == u.cur) { b->activity = Activity::None; b->unread = 0; }
    else {
        if (na >= Activity::Message && na >= b->activity) ++b->unread;
        b->activity = std::max(b->activity, na);
        if (na == Activity::None) { b->activity = na; b->unread = 0; }
    }
    u.sync_tree();
    u.dirty = true;
}

void nx_ui_buffer_joined(nx_key k, int joined) {
    if (Buffer* b = ui().buf(k)) { b->joined = joined != 0; ui().sync_tree(); ui().dirty = true; }
}
void nx_ui_buffer_topic(nx_key k, const char* t) { if (Buffer* b = ui().buf(k)) { b->topic = t ? t : ""; ui().dirty = true; } }
void nx_ui_buffer_modes(nx_key k, const char* m) { if (Buffer* b = ui().buf(k)) { b->modes = m ? m : ""; ui().dirty = true; } }
void nx_ui_buffer_typing(nx_key k, const char* t) { if (Buffer* b = ui().buf(k)) { b->typing = t ? t : ""; ui().dirty = true; } }

void nx_ui_print(nx_key k, const char* text, time_t stamp, int kind) {
    if (Buffer* b = ui().buf(k)) {
        const LineId top = b->chat.empty() ? 0 : b->chat[0].id;
        if (b->view.following()) b->chat.forget_older();
        if (nx_core_pref_int("text_day_sep")) b->chat.add_day_if_new(stamp);
        b->chat.add(text ? text : "", stamp, (kind & NX_LINE_HILIGHT) != 0, line_kind_of(kind));
        if (top && b->chat[0].id != top) b->older_none = false;     // what went can be asked for again
        // the line a join/part run folds into
        if (b->joinpart.pending) { b->joinpart.pending = false; b->joinpart.line = b->chat[b->chat.size() - 1].id; }
        ui().dirty = true;
    }
}

void nx_ui_clear(nx_key k, int lines) { if (Buffer* b = ui().buf(k)) { b->chat.trim(lines); ui().dirty = true; } }

void nx_ui_sending(nx_key k) { if (k == ui().core_key(ui().cur)) ui().dirty = true; }
int nx_ui_focused(void) { return ui().focused ? 1 : 0; }
void nx_ui_bell(void) { ui().effects.push_back(Cmd{maya::EmitHostSequence{"\a"}}); }
void nx_ui_flash(void) { nx_ui_bell(); }
void nx_ui_reply_pick(nx_key k, const char* msgid) {
    Ui& u = ui();
    if (msgid && *msgid) u.set_reply(k, msgid);
    else if (k == u.cur) u.open_reply_picker(k);
    u.dirty = true;
}

int nx_ui_react(nx_key k, const char* who, const char* text, const char* summary) {
    Buffer* b = ui().buf(k);
    if (!b || !who || !text || !b->chat.react(who, text, summary ? summary : "")) return 0;
    ui().dirty = true;
    return 1;
}

void nx_ui_print_older(nx_key k, const char* text, time_t stamp, int kind) {
    if (Buffer* b = ui().buf(k)) b->older.push_back({text ? text : "", stamp, kind});
}

void nx_ui_older_done(nx_key k, int n) {
    Buffer* b = ui().buf(k);
    if (!b) return;
    b->older_asked = false;
    if (n <= 0 || b->older.empty()) { b->older_none = n >= 0; b->older.clear(); ui().dirty = true; return; }
    // newest of the batch first, each on top of the last; a day is said above
    // its first line, so once the line above that is from another
    const bool days = nx_core_pref_int("text_day_sep") != 0;
    std::time_t under = b->chat.empty() ? 0 : b->chat[0].stamp;
    if (days && under) b->chat.drop_top_day(b->older.back().stamp);
    bool said = !b->chat.empty() && b->chat[0].day;
    for (auto it = b->older.rbegin(); it != b->older.rend(); ++it) {
        if (days && under && !said && !ChatBuffer::same_day(it->stamp, under)) b->chat.add_older_day(under);
        b->chat.add_older(it->text, it->stamp, line_kind_of(it->kind), (it->kind & NX_LINE_HILIGHT) != 0);
        under = it->stamp;
        said = false;
    }
    // the top line says its day, unless it's today
    if (days && !ChatBuffer::same_day(under, std::time(nullptr))) b->chat.add_older_day(under);
    b->older.clear();
    ui().dirty = true;
}

void nx_ui_menus_changed(void) {
    // rebuilt on the next tick: the core calls this before it frees the
    // entry (and its children), and not while a menu is open either
    ui().menus_stale = true;
    ui().dirty = true;
}

int nx_ui_line_count(nx_key k) {
    Buffer* b = ui().buf(k);
    return b ? static_cast<int>(b->chat.size()) : 0;
}

const char* nx_ui_line_get(nx_key k, int i, time_t* stamp) {
    static std::string out;
    Buffer* b = ui().buf(k);
    if (!b || i < 0 || static_cast<std::size_t>(i) >= b->chat.size()) return nullptr;
    const ChatLine& l = b->chat[static_cast<std::size_t>(i)];
    if (l.day) return "";
    out = l.left.empty() ? l.right : l.left + "\t" + l.right;
    if (stamp) *stamp = l.stamp;
    return out.c_str();
}

// Joins, parts and quits in a row fold into one line (as in
// the window): "→ alice, bob joined · ← carol left". Anything else
// printed in between starts a new one.
int nx_ui_joinpart(nx_key k, int kind, const char* nick, time_t stamp) {
    Buffer* b = ui().buf(k);
    if (!b || !nick || !*nick) return 0;
    auto& jp = b->joinpart;
    const bool ours = jp.line && !b->chat.empty() && b->chat[b->chat.size() - 1].id == jp.line;
    if (!ours) {
        // the first of a run prints as the event itself
        jp = {};
        jp.first = true;
    }
    auto drop = [](std::vector<std::string>& v, const char* n) {
        auto it = std::find_if(v.begin(), v.end(), [&](const std::string& s) { return !strcasecmp(s.c_str(), n); });
        if (it == v.end()) return false;
        v.erase(it);
        return true;
    };
    if (kind == 0) { drop(jp.left, nick); drop(jp.joined, nick); jp.joined.emplace_back(nick); }
    else if (!drop(jp.joined, nick)) { drop(jp.left, nick); jp.left.emplace_back(nick); }
    if (jp.first && jp.joined.size() + jp.left.size() == 1) {
        // one event prints as usual (reason, host, colours); nx_ui_print
        // records its line so the next one replaces it
        jp.first = false;
        jp.pending = true;
        return 0;
    }
    jp.first = false;
    auto list = [](const std::vector<std::string>& v) {
        std::string s;
        const std::size_t shown = std::min<std::size_t>(v.size(), 12);
        for (std::size_t i = 0; i < shown; ++i) { if (i) s += ", "; s += v[i]; }
        if (v.size() > shown) s += " and " + std::to_string(v.size() - shown) + " more";
        return s;
    };
    std::string t = "*\t";
    if (!jp.joined.empty()) t += "\00303→\017 " + list(jp.joined) + " joined";
    if (!jp.left.empty()) {
        if (!jp.joined.empty()) t += "\u00a0\00314·\017  ";
        t += "\00305←\017 " + list(jp.left) + " left";
    }
    if (jp.joined.empty() && jp.left.empty()) t += std::string("\00314") + nick + " came and went";
    if (ours) b->chat.replace_back(t);
    else { b->chat.add(t, stamp, false, ChatLine::Kind::Status); jp.line = b->chat[b->chat.size() - 1].id; }
    ui().dirty = true;
    return 1;
}

// a desktop notification through the terminal: OSC 777 (VTE, foot,
// WezTerm, Ghostty) or OSC 9 (iTerm2, kitty, Windows Terminal); inside tmux
// wrapped for passthrough
void nx_ui_notify_withdraw(const char*) {}
void nx_ui_window(int) {}
int nx_ui_hidden(void) { return 0; }
void nx_ui_notify(const char* title, const char* body, const char*) {
    auto clean = [](const char* s, std::size_t max) {
        std::string_view all = s ? s : "";
        if (all.size() > max) {
            while (max > 0 && (static_cast<unsigned char>(all[max]) & 0xC0) == 0x80) --max;   // not in the middle of a character
            all = all.substr(0, max);
        }
        auto o = harmless(all);
        std::ranges::replace(o, ';', ',');   // ; splits OSC 777 fields
        return o;
    };
    const std::string t = clean(title, 80), b = clean(body, 240);
    auto env = [](const char* k) { const char* v = std::getenv(k); return std::string(v ? v : ""); };
    const std::string term = env("TERM"), prog = env("TERM_PROGRAM");
    const bool osc777 = !env("VTE_VERSION").empty() || term.rfind("foot", 0) == 0
                        || prog == "WezTerm" || prog == "ghostty" || term == "xterm-ghostty";
    std::string seq = osc777 ? "\x1b]777;notify;" + t + ";" + b + "\x1b\\"
                             : "\x1b]9;" + t + (b.empty() ? "" : ": " + b) + "\x1b\\";
    if (!env("TMUX").empty()) {
        std::string w = "\x1bPtmux;";
        for (char c : seq) { w += c; if (c == '\x1b') w += '\x1b'; }
        seq = w + "\x1b\\";
    }
    ui().effects.push_back(Cmd{maya::EmitHostSequence{std::move(seq)}});
}

// the input box, for scripts: the line on screen for
// the front buffer, the remembered draft for any other; the cursor counts
// characters, as the GUI's does
namespace {
std::size_t cp_to_byte(const std::string& s, int cp) {
    std::size_t i = 0;
    for (int n = 0; i < s.size() && n < cp; ++n) {
        ++i;
        while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i;
    }
    return i;
}
int byte_to_cp(const std::string& s, std::size_t b) {
    int n = 0;
    for (std::size_t i = 0; i < b && i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) ++n;
    return n;
}
}  // namespace

const char* nx_ui_input_get(nx_key k) {
    Ui& u = ui();
    if (k == u.cur) return u.input.text().c_str();
    if (Buffer* b = u.buf(k)) return b->draft.c_str();
    return "";
}
int nx_ui_input_cursor(nx_key k) {
    Ui& u = ui();
    if (k == u.cur) return byte_to_cp(u.input.text(), u.input.cursor());
    if (Buffer* b = u.buf(k)) return byte_to_cp(b->draft, b->draft_cursor);
    return 0;
}
void nx_ui_input_set(nx_key k, const char* text) {
    Ui& u = ui();
    std::string t = text ? text : "";
    if (k == u.cur) u.input.set(std::move(t));
    else if (Buffer* b = u.buf(k)) { b->draft_cursor = t.size(); b->draft = std::move(t); }
    u.dirty = true;
}
void nx_ui_input_set_cursor(nx_key k, int delta, int pos) {
    Ui& u = ui();
    if (k == u.cur) {
        const std::string& s = u.input.text();
        const int p = std::max(0, pos + (delta ? byte_to_cp(s, u.input.cursor()) : 0));
        u.input.set(s, cp_to_byte(s, p));
    } else if (Buffer* b = u.buf(k)) {
        const int p = std::max(0, pos + (delta ? byte_to_cp(b->draft, b->draft_cursor) : 0));
        b->draft_cursor = cp_to_byte(b->draft, p);
    }
    u.dirty = true;
}

void nx_ui_users_clear(nx_key k) {
    if (Buffer* b = ui().buf(k)) { b->users.clear(); b->total = b->ops = 0; if (k == ui().cur) ui().users_stale = true; ui().dirty = true; }
}

void nx_ui_user_set(nx_key k, const char* nick, char prefix, int flags, int me, int pos, const char* display) {
    Buffer* b = ui().buf(k);
    if (!b) return;
    UserEntry e{nick ? nick : "", prefix == ' ' ? '\0' : prefix, (flags & NX_USER_AWAY) != 0, me != 0, (flags & NX_USER_BOT) != 0,
                display ? display : ""};
    if (pos >= 0 && static_cast<std::size_t>(pos) <= b->users.size()) b->users.insert(b->users.begin() + pos, std::move(e));
    else b->users.push_back(std::move(e));
    if (k == ui().cur) ui().users_stale = true;
    ui().dirty = true;
}

void nx_ui_user_remove(nx_key k, const char* nick) {
    Buffer* b = ui().buf(k);
    if (!b) return;
    std::erase_if(b->users, [&](const UserEntry& e) { return e.nick == nick; });
    if (k == ui().cur) ui().users_stale = true;
    ui().dirty = true;
}

void nx_ui_users_count(nx_key k, int total, int ops) {
    if (Buffer* b = ui().buf(k)) { b->total = total; b->ops = ops; if (k == ui().cur) ui().users_stale = true; ui().dirty = true; }
}

void nx_ui_network_new(nx_key n, const char* name) {
    Ui& u = ui();
    if (!u.nets.count(n)) u.net_order.push_back(n);
    u.nets[n].name = name ? name : "";
    u.dirty = true;
}
void nx_ui_network_free(nx_key n) {
    Ui& u = ui();
    u.nets.erase(n);
    u.net_order.erase(std::remove(u.net_order.begin(), u.net_order.end(), n), u.net_order.end());
    u.dirty = true;
}
void nx_ui_network_name(nx_key n, const char* name) { ui().nets[n].name = name ? name : ""; ui().dirty = true; }
void nx_ui_network_nick(nx_key n, const char* nick) { ui().nets[n].nick = nick ? nick : ""; ui().dirty = true; }
void nx_ui_network_state(nx_key n, int c, int cing) {
    auto& net = ui().nets[n];
    net.connected = c != 0; net.connecting = cing != 0;
    ui().sync_tree();
    ui().dirty = true;
}
void nx_ui_network_lag(nx_key n, double s) { ui().nets[n].lag = s; ui().dirty = true; }
void nx_ui_network_away(nx_key n, int away) { ui().nets[n].away = away != 0; ui().build_menubar(); ui().dirty = true; }

void nx_ui_message(const char* text, int error) {
    Ui& u = ui();
    std::string t = text ? strip_irc(text) : "";
    if (error) u.queue_dialog({0, "nexchat", t, "", nullptr, nullptr, nullptr, true});
    else u.flash(t);
    u.dirty = true;
}

void nx_ui_prompt(const char* title, const char* initial, nx_str_done done, void* ud) {
    ui().queue_dialog({2, "nexchat", title ? title : "", initial ? initial : "", done, nullptr, ud});
}
int nx_ui_choose_file(const char*, const char*, int, nx_files_done, void*) { return 0; }   // a path is typed

void nx_ui_confirm(const char* message, nx_yes_done done, void* ud) {
    ui().queue_dialog({1, "nexchat", message ? message : "", "", nullptr, done, ud});
}

void nx_ui_open_network_list(void) {
    ui().netlist.open();
    ui().dirty = true;
}

void nx_ui_chanlist_begin(nx_key net) {
    Ui& u = ui();
    if (!u.chanlist.is_open() || u.chanlist.net() != net) {
        auto it = u.nets.find(net);
        u.chanlist.open(net, it == u.nets.end() ? "" : it->second.name);
    }
    u.chanlist.begin();
    u.dirty = true;
}

void nx_ui_chanlist_add(nx_key net, const char* chan, int users, const char* topic) {
    Ui& u = ui();
    if (u.chanlist.is_open() && u.chanlist.net() == net) u.chanlist.add(chan ? chan : "", users, topic ? topic : "");
    u.dirty = true;
}

void nx_ui_chanlist_end(nx_key net) {
    Ui& u = ui();
    if (u.chanlist.is_open() && u.chanlist.net() == net) u.chanlist.end();
    u.dirty = true;
}

void nx_ui_lists_changed(void) {
    if (ui().people.is_open()) ui().people.reload();
    ui().dirty = true;
}

void nx_ui_dcc_changed(void) {
    if (ui().transfers.is_open()) ui().transfers.reload();
    ui().dirty = true;
}

void nx_ui_url_added(void) {
    if (ui().tools.is_open(Tools::Kind::Urls)) ui().tools.reload();
    ui().dirty = true;
}
void nx_ui_mentions_changed(void) {
    if (ui().tools.is_open(Tools::Kind::Mentions)) ui().tools.reload();
    ui().dirty = true;
}
void nx_ui_plugins_changed(void) {
    if (ui().tools.is_open(Tools::Kind::Plugins)) ui().tools.reload();
    ui().dirty = true;
}
void nx_ui_ban_add(nx_key buf, int kind, const char* mask, const char* who, const char* when) {
    ui().tools.ban_add(buf, kind, mask ? mask : "", who ? who : "", when ? when : "");
    ui().dirty = true;
}
void nx_ui_ban_end(nx_key buf) {
    ui().tools.ban_end(buf);
    ui().dirty = true;
}

int nx_ui_open_transfers(int passive) {
    Ui& u = ui();
    const bool was = u.transfers.is_open();
    // passive (an offer arriving): don't throw a window over what you're doing
    if (!was && !passive) u.transfers.open();
    u.dirty = true;
    return was ? 1 : 0;
}

void nx_ui_rawlog(nx_key net, const char* line, int outbound) {
    ui().rawlog(net, line ? line : "", outbound != 0);
}

void nx_ui_bouncer_changed(void) { ui().dirty = true; }

void nx_ui_open_bouncer(int from) {
    ui().bouncer.open(from);
    ui().dirty = true;
}

}  // extern "C"
