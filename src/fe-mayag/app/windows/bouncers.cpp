// SPDX-License-Identifier: MIT
// bouncers.cpp: the Bouncers window (Server > Bouncer...)
//
// Laid out as the Network List is: the bouncers, each with its networks under
// it, and a column of buttons for the one that's chosen. Adding a bouncer and
// a network's login are pages of their own. All of the work is bridge-bnc.h's.

#include "tools.hpp"

#include "pickers.hpp"
#include "windows.hpp"
#include "paint.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace nx::gui {

using namespace mayag;

namespace {

// the entries, in order: a new bouncer's, then "Nick and login"'s
enum { F_ADDR, F_USER, F_PASS, F_NICK, F_ACCOUNT, F_ACCPASS, F_REAL, F_USERNAME, F_COUNT };

struct Row { int net; std::string name, state, who; bool mine, up; };
struct Remote {
    int net;
    std::string name, where, user, error;
    bool live, connecting;
    struct Net { std::string id, name, host, nick, state, error; };
    std::vector<Net> nets;
};

/// A line of the list. a: its row or remote; b: which of the remote's networks.
struct Item {
    enum Kind { mine, mine_net, remote, remote_net } kind;
    std::size_t a = 0, b = 0;
    std::string key, name, state, about;    // key: finds it again when the list is refilled
    bool up = false;
};

enum class Page { list, add, login };

/// What the buttons do: node "bnc-do" i.
enum Act { SET_UP, START, STOP, PASSWORD, REMOVE_MINE, KEEP, LOGIN, CONNECT, ADD_NET, FORGET, OPEN, REMOVE_NET,
           ADD, CLOSE, BACK, CHECK, FINISH, SAVE, CHAN_ADD, CHAN_DEL, ACT_COUNT };

struct {
    Page page = Page::list;
    ScrollState scroll{}, chan_scroll{};
    std::vector<Item> items;
    std::string at;                         // the chosen one's key
    int chan = 0;                           // the chosen channel
    std::array<std::string, F_COUNT> text;
    std::array<std::vector<float>, F_COUNT> xs;
    int from = -1;                          // the network it was opened for
    std::vector<Row> rows;
    std::vector<Remote> remotes;
    std::string progress;                   // a network being moved on
    // the check of a new bouncer
    std::intptr_t gen = 0;                  // an answer for an older address is dropped
    bool checking = false, checked = false, trust = false, untrusted = false, need_trust = false;
    std::string kind, status;
    int ident = -1;                         // the network whose login is being edited
    std::vector<std::pair<std::string, std::string>> channels;   // ... and its channels
} g;

std::string str(const char* s) { return s ? s : ""; }
std::string own(char* s) { std::string r = str(s); nx_core_free(s); return r; }

/// Run something that may fail with a sentence for the user.
template <class F> bool attempt(F&& f) {
    char* err = nullptr;
    const bool ok = f(&err) != 0;
    if (!ok) tell(err ? err : "That didn't work.");
    nx_core_free(err);
    return ok;
}

void to_list() {
    g.page = Page::list;
    g.ident = -1;
    entry_state() = {};
}

void reset_check() {
    ++g.gen;
    g.checking = g.checked = g.trust = g.untrusted = g.need_trust = false;
    g.kind.clear();
    g.status.clear();
}
void probed(void* ud, const nx_probe* r) {
    if (reinterpret_cast<std::intptr_t>(ud) != g.gen) return;
    g.checking = false;
    g.kind = str(r->kind);
    g.untrusted = r->cert_untrusted != 0;
    g.need_trust = r->need_trust != 0;
    g.checked = r->error == nullptr && !g.kind.empty() && !g.need_trust;
    if (g.need_trust) g.status = str(r->seen) + " is there, but its certificate can't be verified (" + str(r->cert_why) + "). Your password was not sent.";
    else if (r->error) g.status = r->error;
    else if (g.kind == "plain") { g.status = "That's an ordinary IRC server, not a bouncer."; g.checked = false; }
    else if (g.kind == "persist") g.status = "This server keeps you online itself: Connect logs in with that account.";
    else g.status = "Logged in to " + g.kind + (r->networks && *r->networks ? std::string{". It has: "} + r->networks : ".");
    state().stale = true;
}
void check_bouncer() {
    const bool trust = g.trust;
    reset_check();
    g.trust = trust;
    g.checking = nx_bnc_probe(g.text[F_ADDR].c_str(), trust, g.text[F_USER].c_str(), g.text[F_PASS].c_str(), probed, reinterpret_cast<void*>(g.gen)) != 0;
    g.status = g.checking ? "Checking..." : "That isn't an address. Try irc.example.org or irc.example.org:6697.";
}
void adopted(void*, const char* text, int done, int ok) {
    g.progress = done && ok ? "" : str(text);
    state().stale = true;
}
void reload_channels() {
    g.channels.clear();
    std::string line;
    for (const char c : own(nx_bnc_channels(g.ident)) + "\n") {
        if (c != '\n') { line += c; continue; }
        const auto tab = line.find('\t');
        if (!line.empty()) g.channels.emplace_back(line.substr(0, tab), tab == std::string::npos ? "" : line.substr(tab + 1));
        line.clear();
    }
    g.chan = std::clamp(g.chan, 0, std::max(0, static_cast<int>(g.channels.size()) - 1));
}
void open_ident(int net) {
    nx_bnc_ident e{};
    nx_bnc_ident_get(net, &e);
    g.ident = net;
    g.text[F_NICK] = e.same ? "" : str(e.nick);
    g.text[F_ACCOUNT] = e.has_account ? str(e.account) : "";
    g.text[F_ACCPASS].clear();
    g.text[F_REAL] = str(e.realname);
    g.text[F_USERNAME] = str(e.username);
    nx_bnc_ident_free(&e);
    reload_channels();
    g.page = Page::login;
}
void save_ident() {
    nx_bnc_ident e{};
    nx_bnc_ident_get(g.ident, &e);      // what isn't on the page stays as it is
    const auto opt = [](const std::string& s) { return s.empty() ? nullptr : s.c_str(); };
    const bool ok = attempt([&](char** err) {
        return nx_bnc_ident_save(g.ident, opt(g.text[F_NICK]), opt(g.text[F_ACCOUNT]), g.text[F_ACCPASS].c_str(), g.text[F_REAL].c_str(),
                                 g.text[F_USERNAME].c_str(), "", e.away, e.enabled, str(e.commands).c_str(), err);
    });
    nx_bnc_ident_free(&e);
    if (ok) to_list();
}

Node field(const Ui& u, std::string_view caption, std::size_t i, bool password = false, std::string_view hint = {}) {
    EntryOpts o = entry_opts("bnc", i, &g.xs[i], password);
    o.placeholder = hint;
    const float w = std::clamp(u.card_w - 24 - 16 - 100, 120.0f, 260.0f);      // a card's; a classic form fills the row
    return form_row(u, caption, {}, (h(node(entry(u, "bnc", g.text[i], std::move(o), i)) | grow(1, 1)) | width(w)).build(), true);
}

int picked() {
    for (std::size_t i = 0; i < g.items.size(); ++i) if (g.items[i].key == g.at) return static_cast<int>(i);
    return g.items.empty() ? -1 : 0;
}
/// "can't connect: no such host" and "connects directly (host)", for the
/// list's narrow column: the rest is under the list.
std::string brief(std::string s) {
    s.resize(std::min({s.size(), s.find(": "), s.find(" (")}));
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}
std::string sentence(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

void fill_items() {
    g.items.clear();
    const int st = nx_bnc_state();
    if (st == NX_MYBNC_AVAILABLE && g.remotes.empty())
        g.items.push_back({Item::mine, 0, 0, "mine", "This computer", "Not set up", "soju is installed. Set it up and nexchat keeps you online while its window is closed."});
    if (st == NX_MYBNC_SET_UP) {
        const bool up = nx_bnc_running() != 0;
        g.items.push_back({Item::mine, 0, 0, "mine", "This computer", up ? "Running" : "Stopped",
                           up ? "Port " + std::to_string(nx_bnc_port()) + ", as " + str(nx_bnc_user()) + ", kept by " + str(nx_bnc_kept_by())
                              : "Its networks are offline until you start it.", up});
        for (std::size_t i = 0; i < g.rows.size(); ++i) {
            const Row& r = g.rows[i];
            g.items.push_back({Item::mine_net, i, 0, "mine/" + std::to_string(r.net), r.name, brief(r.state), sentence(r.state) + (r.who.empty() || !r.up ? "" : ", " + r.who), r.up});
        }
    }
    for (std::size_t i = 0; i < g.remotes.size(); ++i) {
        const Remote& r = g.remotes[i];
        const std::string key = "at/" + std::to_string(r.net);
        g.items.push_back({Item::remote, i, 0, key, r.name, r.live ? "Connected" : r.connecting ? "Connecting\u2026" : !r.error.empty() ? "Can't connect" : "Not connected",
                           !r.error.empty() && !r.live ? sentence(r.error) : r.where + ", as " + r.user, r.live});
        for (std::size_t k = 0; k < r.nets.size(); ++k) {
            const Remote::Net& n = r.nets[k];
            g.items.push_back({Item::remote_net, i, k, key + "/" + n.id, n.name, n.error.empty() ? brief(n.state) : "Can't connect",
                               !n.error.empty() ? sentence(n.error) : n.host.empty() ? "As " + n.nick : n.host + ", as " + n.nick, n.state == "connected"});
        }
    }
    if (const int i = picked(); i >= 0) g.at = g.items[static_cast<std::size_t>(i)].key;
}

/// Do what a button says, to the chosen line.
void act(Act a, std::string& copy) {
    const int at = picked();
    const Item* it = at >= 0 ? &g.items[static_cast<std::size_t>(at)] : nullptr;
    const auto is = [&](Item::Kind k) { return it != nullptr && it->kind == k; };
    const Row* row = is(Item::mine_net) ? &g.rows[it->a] : nullptr;
    const Remote* remote = is(Item::remote) || is(Item::remote_net) ? &g.remotes[it->a] : nullptr;
    const Remote::Net* net = is(Item::remote_net) ? &remote->nets[it->b] : nullptr;
    switch (a) {
        case SET_UP: attempt([](char** e) { return nx_bnc_setup(e); }); break;
        case START: attempt([](char** e) { return nx_bnc_start(e); }); break;
        case STOP: nx_bnc_stop(); break;
        case PASSWORD: copy = own(nx_bnc_password()); break;
        case REMOVE_MINE: confirm("Remove the bouncer and its message history? The networks on it go back to connecting directly.", [] { attempt([](char** e) { return nx_bnc_remove(e); }); }); break;
        case KEEP:
            if (row == nullptr) break;
            if (row->mine) attempt([&](char** e) { return nx_bnc_release(row->net, e); });
            else nx_bnc_adopt(row->net, adopted, nullptr);
            break;
        case LOGIN: if (row != nullptr && row->mine) { g.chan = 0; open_ident(row->net); } break;
        case CONNECT: if (remote != nullptr) nx_rbnc_connect(remote->net); break;
        case ADD_NET:
            if (remote != nullptr && remote->live)
                ask("Address of the network to add:", "", [n = remote->net](bool ok, const std::string& s) {
                    if (ok && !s.empty()) attempt([&](char** e) { return nx_rbnc_add(n, "", s.c_str(), e); });
                });
            break;
        case FORGET: if (remote != nullptr) confirm("Forget " + remote->name + "? It stays as it is; nexchat only drops its entry.", [n = remote->net] { nx_rbnc_forget(n); }); break;
        case OPEN: if (net != nullptr) nx_rbnc_open(remote->net, net->name.c_str()); break;
        case REMOVE_NET:
            if (net != nullptr)
                confirm("Remove " + net->name + " from " + remote->name + "? The bouncer leaves it.", [n = remote->net, id = net->id] { attempt([&](char** e) { return nx_rbnc_del(n, id.c_str(), e); }); });
            break;
        case ADD:
            reset_check();
            g.page = Page::add;
            entry_focus("bnc", F_ADDR, true);
            break;
        case CLOSE: tool_close(Tool::bouncers); break;
        case BACK: to_list(); break;
        case CHECK: if (!g.checking && !g.text[F_ADDR].empty()) check_bouncer(); break;
        case FINISH: {
            if (!g.checked) break;
            int made = -1;
            const bool ok = attempt([&](char** e) {
                if (g.kind == "persist") return g.from >= 0 ? nx_bnc_setup_persist(g.from, g.text[F_USER].c_str(), g.text[F_PASS].c_str(), e) : 0;
                made = nx_bnc_setup_bouncer(g.from, g.text[F_ADDR].c_str(), g.text[F_USER].c_str(), g.text[F_PASS].c_str(), g.trust && g.untrusted, "", "", "", e);
                return made >= 0 ? 1 : 0;
            });
            if (!ok) break;
            for (const int f : {F_ADDR, F_USER, F_PASS}) g.text[static_cast<std::size_t>(f)].clear();
            reset_check();
            if (made >= 0) g.at = "at/" + std::to_string(made);
            to_list();
            break;
        }
        case SAVE: save_ident(); break;
        case CHAN_ADD:
            ask("Channel to stay in:", "#", [n = g.ident](bool ok, const std::string& c) {
                if (ok && c.size() > 1 && attempt([&](char** e) { return nx_bnc_channel_add(n, c.c_str(), e); }) && g.ident == n) reload_channels();
            });
            break;
        case CHAN_DEL:
            if (g.chan < static_cast<int>(g.channels.size())
                && attempt([&](char** e) { return nx_bnc_channel_del(g.ident, g.channels[static_cast<std::size_t>(g.chan)].first.c_str(), e); })) reload_channels();
            break;
        case ACT_COUNT: break;
    }
}
/// A double click, or Return.
void act_first(std::string& copy) {
    const int at = picked();
    if (at < 0) return;
    const Item it = g.items[static_cast<std::size_t>(at)];
    switch (it.kind) {
        case Item::mine: if (nx_bnc_state() == NX_MYBNC_AVAILABLE) act(SET_UP, copy); else if (!it.up) act(START, copy); break;
        case Item::mine_net: act(LOGIN, copy); break;
        // not to disconnect: that's its button's
        case Item::remote: if (!g.remotes[it.a].live && !g.remotes[it.a].connecting) act(CONNECT, copy); break;
        case Item::remote_net: act(OPEN, copy); break;
    }
}
void act_delete(std::string& copy) {
    const int at = picked();
    if (at < 0) return;
    switch (g.items[static_cast<std::size_t>(at)].kind) {
        case Item::mine: if (nx_bnc_state() == NX_MYBNC_SET_UP) act(REMOVE_MINE, copy); break;
        case Item::mine_net: break;
        case Item::remote: act(FORGET, copy); break;
        case Item::remote_net: act(REMOVE_NET, copy); break;
    }
}

constexpr float side_w = 116;       // the buttons' column, whatever they say

Node act_button(const Ui& u, Act a, std::string_view text, bool on = true, bool is_default = false, float least = 84) {
    return button(u, "bnc-do", text, {.is_default = is_default, .sensitive = on, .min_width = least}, static_cast<std::size_t>(a));
}
/// A list and its buttons, side by side, taking the height that's left.
Node beside(const Ui& u, Node list, std::vector<Node> buttons) {
    return (h(node(std::move(list)) | grow(1, 1) | min_size(0, 0), node(v_list(std::move(buttons)) | gap(6) | align(Align::stretch) | width(side_w)))
            | gap(8) | align(Align::stretch) | grow(1, 1) | min_size(0, 84) | pad(0, 0, 0, u.L.modern() ? 0.0f : form_indent) | fill_width()).build();
}
Node over(Node list, Node hint) {
    return (z(node(std::move(list)) | fill_both(), node(std::move(hint)) | fill_both()) | fill_both()).build();
}
/// What a page says, lined up with its form.
Node says(const Ui& u, std::string_view s) {
    return (h(small_text(u, s) | grow(1, 1) | min_size(0, 0)) | pad(0, 0, 0, u.L.modern() ? 2.0f : form_indent) | fill_width()).build();
}

std::vector<Node> list_page(const Ui& u) {
    ListState ls;
    for (std::size_t i = 0; i < g.items.size(); ++i) {
        const Item& it = g.items[i];
        const int r = static_cast<int>(i);
        ls.rows.push_back({it.name, it.state});
        if (it.kind == Item::mine || it.kind == Item::remote) ls.bold.push_back(r); else ls.indented.push_back(r);
        if (!it.up) ls.row_ink.push_back({r, u.L.ui.dim});
    }
    const int at = picked();
    ls.selected = {at};
    ls.headers = false;
    ls.scroll = &g.scroll;
    Node list = list_view(u, "bnc-list", "bnc-head", {{"Bouncer", 0, true}, {"", 0}}, ls);
    if (g.items.empty()) list = over(std::move(list), empty_state(u, "No bouncer yet", "It stays in your channels while nexchat is closed, and shows you what you missed."));

    std::vector<Node> b;
    const auto put = [&](Act a, std::string_view text, bool on = true) { b.push_back(act_button(u, a, text, on)); };
    std::string about;
    if (at >= 0) {
        const Item& it = g.items[static_cast<std::size_t>(at)];
        about = it.about;
        switch (it.kind) {
            case Item::mine:
                if (nx_bnc_state() == NX_MYBNC_AVAILABLE) { put(SET_UP, "_Set Up"); break; }
                if (it.up) put(STOP, "S_top"); else put(START, "_Start");
                put(PASSWORD, "Copy _Password");
                put(REMOVE_MINE, "_Remove\u2026");
                break;
            case Item::mine_net:
                put(KEEP, g.rows[it.a].mine ? "_Take Off" : "_Keep Online", nx_bnc_running() != 0);
                put(LOGIN, "_Login\u2026", g.rows[it.a].mine);
                break;
            case Item::remote:
                put(CONNECT, it.up || g.remotes[it.a].connecting ? "_Disconnect" : "_Connect");
                put(ADD_NET, "Add _Network\u2026", it.up);
                put(FORGET, "_Forget\u2026");
                break;
            case Item::remote_net:
                put(OPEN, "_Open");
                put(ADD_NET, "Add _Network\u2026");
                put(REMOVE_NET, "_Remove\u2026");
                break;
        }
    }
    b.push_back(spacer().build());
    put(ADD, "Add _Bouncer\u2026");

    std::vector<Node> v = nodes(card_title(u, "Bouncers", true), beside(u, std::move(list), std::move(b)));
    v.push_back(says(u, !g.progress.empty() ? g.progress : about.empty() ? " " : about));
    if (nx_bnc_state() == NX_MYBNC_SET_UP) {
        v.push_back(card_title(u, "On this computer"));
        std::vector<Node> own_ = nodes(check_row(u, "Let my other devices connect to it", nx_bnc_remote() ? "On port " + std::to_string(nx_bnc_remote_port()) : std::string{}, "bnc-own", nx_bnc_remote() != 0, nx_bnc_running() != 0, 0));
        if (nx_bnc_can_systemd()) own_.push_back(check_row(u, "Start it with the computer", {}, "bnc-own", str(nx_bnc_kept_by()) == "systemd", true, 1));
        v.push_back(form_box(u, std::move(own_)));
    }
    v.push_back((node(paint::separator(u.L)) | margin(4, 0, 2, 0)).build());
    v.push_back((h(spacer(), node(act_button(u, CLOSE, "_Close"))) | align(Align::center) | fill_width()).build());
    return v;
}

/// Back at the left, what the page is for at the right.
void foot(const Ui& u, std::vector<Node>& v, Node go) {
    v.push_back((node(paint::separator(u.L)) | margin(4, 0, 2, 0)).build());
    v.push_back((h(node(act_button(u, BACK, "_Back")), spacer(), node(std::move(go))) | align(Align::center) | fill_width()).build());
}

std::vector<Node> add_page(const Ui& u) {
    std::vector<Node> v = nodes(card_title(u, "Add a bouncer", true), says(u, "The address and login of your soju or ZNC. The address is like irc.example.org:6697."),
        form_box(u, nodes(field(u, "Address", F_ADDR, false, "irc.example.org:6697"), field(u, "User name", F_USER), field(u, "Password", F_PASS, true))));
    if (!g.status.empty()) v.push_back(says(u, g.status));
    if (g.need_trust || g.trust) v.push_back((h(node(check(u, "bnc-trust", g.trust, "I know this bouncer: trust its certificate"))) | pad(0, 0, 0, u.L.modern() ? 2.0f : form_indent)).build());
    v.push_back(spacer().build());
    if (nx_bnc_state() == NX_MYBNC_NONE) v.push_back(says(u, "Don't have one? Install soju, and nexchat can run it on this computer."));
    // one button: the login is tried before anything is saved
    foot(u, v, g.checked ? act_button(u, FINISH, "C_onnect", true, true) : act_button(u, CHECK, g.checking ? "Checking\u2026" : "C_heck", !g.checking && !g.text[F_ADDR].empty(), true));
    return v;
}

std::vector<Node> login_page(const Ui& u) {
    ListState ls;
    for (const auto& [name, about] : g.channels) ls.rows.push_back({name, brief(about)});
    ls.selected = {g.chan};
    ls.headers = false;
    ls.scroll = &g.chan_scroll;
    Node list = list_view(u, "bnc-chan", "bnc-chead", {{"Channel", 0, true}, {"", 0}}, ls);
    if (g.channels.empty()) list = over(std::move(list), empty_state(u, "No channels", "It stays in those added here."));
    std::string name;
    for (const Row& r : g.rows) if (r.net == g.ident) name = r.name;
    std::vector<Node> v = nodes(card_title(u, name.empty() ? "Nick and login" : "You on " + name, true),
        form_box(u, nodes(field(u, "Nick name", F_NICK, false, "The same as everywhere"), field(u, "Account", F_ACCOUNT, false, "None"), field(u, "Password", F_ACCPASS, true, "Unchanged"),
                          field(u, "Real name", F_REAL), field(u, "User name", F_USERNAME))),
        card_title(u, "Channels it stays in"),
        beside(u, std::move(list), nodes(act_button(u, CHAN_ADD, "_Add\u2026"), act_button(u, CHAN_DEL, "_Remove", !g.channels.empty()))));
    foot(u, v, act_button(u, SAVE, "_Save", true, true));
    return v;
}

}  // namespace

void bouncers_open(int from) {
    g.from = from;
    to_list();
    tool_open(Tool::bouncers);
}
void bouncers_sync() {
    g.rows.clear();
    if (nx_bnc_state() == NX_MYBNC_SET_UP) {
        nx_bnc_row* r = nullptr;
        const int n = nx_bnc_rows(g.from, &r);
        for (int i = 0; i < n; ++i) g.rows.push_back({r[i].net, str(r[i].name), str(r[i].state), str(r[i].who), r[i].mine != 0, r[i].up != 0});
        nx_bnc_rows_free(r, n);
    }
    g.remotes.clear();
    nx_rbnc* b = nullptr;
    const int n = nx_rbnc_list(&b);
    for (int i = 0; i < n; ++i) {
        Remote m{b[i].net, str(b[i].name), str(b[i].where), str(b[i].user), str(b[i].error), b[i].live != 0, b[i].connecting != 0, {}};
        for (int k = 0; k < b[i].n; ++k) {
            const nx_rnet& x = b[i].nets[k];
            m.nets.push_back({str(x.id), str(x.name), str(x.host), str(x.nick), str(x.state), str(x.error)});
        }
        g.remotes.push_back(std::move(m));
    }
    nx_rbnc_list_free(b, n);
    fill_items();
}

Node bouncers_view(const Ui& window) {
    const Ui u = window.in_cards(window.c.size.x - 28, 96);
    std::vector<Node> v = g.page == Page::add ? add_page(u) : g.page == Page::login ? login_page(u) : list_page(u);
    return (v_list(std::move(v)) | gap(7) | pad(14) | align(Align::stretch) | fill_both() | bg(u.L.ui.bg)).build();
}

bool bouncers_click(const ToolClick& c, std::string& copy) {
    if (const int i = which(c.node, "bnc-list", g.items.size()); i >= 0) {
        g.at = g.items[static_cast<std::size_t>(i)].key;
        if (c.count >= 2) act_first(copy);
        return true;
    }
    if (const int i = which(c.node, "bnc-chan", g.channels.size()); i >= 0) { g.chan = i; return true; }
    if (const int i = which(c.node, "bnc-do", ACT_COUNT); i >= 0) { act(static_cast<Act>(i), copy); return true; }
    if (const int i = which(c.node, "bnc-own", 2); i >= 0) {
        if (i == 0) attempt([](char** e) { return nx_bnc_set_remote(!nx_bnc_remote(), e); });
        else attempt([](char** e) { return nx_bnc_set_systemd(str(nx_bnc_kept_by()) != "systemd", e); });
        return true;
    }
    if (c.node == node_id("bnc-trust")) {
        // on: check again, now with the password; off: nothing found with it stands
        const bool on = !g.trust;
        reset_check();
        g.trust = on;
        if (on) check_bouncer();
        return true;
    }
    return false;
}

bool bouncers_key(Key k, Mods m) {
    std::string copy;
    if (g.page == Page::list) {
        const int n = static_cast<int>(g.items.size()), at = picked();
        if (at < 0) return false;
        if (k == Key::up || k == Key::down) {
            const int to = std::clamp(at + (k == Key::down ? 1 : -1), 0, n - 1);
            g.at = g.items[static_cast<std::size_t>(to)].key;
            keep_in_view(g.scroll, to, n);
        }
        else if (k == Key::enter) act_first(copy);
        else if (k == Key::del) act_delete(copy);
        else return false;
        return true;
    }
    if (k == Key::escape) { to_list(); return true; }
    if (k == Key::enter) { act(g.page == Page::login ? SAVE : g.checked ? FINISH : CHECK, copy); return true; }
    if (k == Key::tab) {
        const std::size_t first = g.page == Page::add ? F_ADDR : F_NICK, count = g.page == Page::add ? 3 : 5;
        const std::size_t at = entry_state().id == "bnc" && entry_state().i >= first ? entry_state().i - first : m.shift ? 0 : count - 1;
        entry_focus("bnc", first + (at + (m.shift ? count - 1 : 1)) % count, true);
        return true;
    }
    return false;
}
bool bouncers_password(const Entry& e) { return e.is("bnc", F_PASS) || e.is("bnc", F_ACCPASS); }

ScrollState* bouncers_scroll(std::uint64_t node) {
    if (node == node_id("bnc-list-area") || which(node, "bnc-list", g.items.size()) >= 0) return &g.scroll;
    if (node == node_id("bnc-chan-area") || which(node, "bnc-chan", g.channels.size()) >= 0) return &g.chan_scroll;
    return nullptr;
}
ScrollState* bouncers_bar(std::uint64_t node, ScrollPart& part) {
    if (const auto p = scroll_part(node, "bnc-list-sb")) { part = *p; return &g.scroll; }
    if (const auto p = scroll_part(node, "bnc-chan-sb")) { part = *p; return &g.chan_scroll; }
    return nullptr;
}
bool bouncers_entry_at(std::uint64_t node, std::string& id, std::size_t& i) {
    const int k = which(node, "bnc", F_COUNT);
    if (k < 0) return false;
    id = "bnc";
    i = static_cast<std::size_t>(k);
    return true;
}
std::string* bouncers_entry_text(std::string_view id, std::size_t i) { return id == "bnc" && i < F_COUNT ? &g.text[i] : nullptr; }
std::vector<float>* bouncers_entry_xs(std::string_view id, std::size_t i) { return id == "bnc" && i < F_COUNT ? &g.xs[i] : nullptr; }
void bouncers_entry_changed(std::size_t i) { if (i <= F_PASS) reset_check(); }

}  // namespace nx::gui
