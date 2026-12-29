// SPDX-License-Identifier: MIT
// netlist.cpp: the Network List and its editor

#include "app.hpp"

namespace nx::gui {

static const char* const charsets[] = {"UTF-8 (Unicode)", "CP1252 (Windows-1252)", "ISO-8859-15 (Western Europe)", "ISO-8859-2 (Central Europe)",
    "ISO-8859-7 (Greek)", "ISO-8859-8 (Hebrew)", "ISO-8859-9 (Turkish)", "ISO-2022-JP (Japanese)", "SJIS (Japanese)",
    "CP949 (Korean)", "KOI8-R (Cyrillic)", "CP1251 (Cyrillic)", "CP1256 (Arabic)", "CP1257 (Baltic)", "GB18030 (Chinese)", "TIS-620 (Thai)"};

void netlist_fill() {
    NetworkListState& l = w().nl;
    const int keep = l.selected >= 0 && l.selected < static_cast<int>(w().nl_index.size()) ? w().nl_index[static_cast<std::size_t>(l.selected)] : 0;
    l.networks.clear();
    l.favourites.clear();
    w().nl_index.clear();
    l.selected = 0;
    const auto lower = [](std::string x) { for (char& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return x; };
    for (int i = 0; i < nx_core_net_count(); ++i) {
        nx_net n;
        nx_core_net_get(i, &n);
        const std::string name = take(n.name);
        if ((!l.favourites_only || n.favorite) && (l.filter.empty() || lower(name).find(lower(l.filter)) != std::string::npos)) {
            if (i == keep) l.selected = static_cast<int>(l.networks.size());
            if (n.favorite) l.favourites.push_back(static_cast<int>(l.networks.size()));
            l.networks.push_back(name);
            w().nl_index.push_back(i);
        }
        nx_core_net_free(&n);
    }
}

void netlist_open() {
    NetworkListState& l = w().nl;
    char *a = nullptr, *b = nullptr, *c = nullptr, *u = nullptr;
    nx_core_user_get(&a, &b, &c, &u);
    l.nick1 = take(a); l.nick2 = take(b); l.nick3 = take(c); l.user = take(u);
    for (char* p : {a, b, c, u}) nx_core_gfree(p);
    l.skip = nx_core_slist_skip() != 0;
    if (!w().netlist) { entry_commit(); w().entry = {}; l.filter.clear(); l.favourites_only = false; }
    netlist_fill();
    if (!w().netlist) {
        // on the network used last, as HexChat does, with some rows above it
        const auto at = std::ranges::find(w().nl_index, pref("gui_slist_select"));
        l.selected = at == w().nl_index.end() ? 0 : static_cast<int>(at - w().nl_index.begin());
        l.scroll.offset.y = 23.0f * static_cast<float>(std::max(l.selected - 4, 0));
    }
    w().netlist = true;
}

int netlist_picked() {
    const auto& v = w().nl_index;
    const int i = w().nl.selected;
    return i >= 0 && i < static_cast<int>(v.size()) ? v[static_cast<std::size_t>(i)] : -1;
}

/// Connect to the picked network, and close the list. It's picked again next time.
void netlist_connect() {
    entry_commit();
    const int at = netlist_picked();
    if (at < 0) return;
    set_pref("gui_slist_select", at);
    nx_core_net_connect(at);
    w().netlist = false;
}

void netedit_open(int i) {
    if (i < 0) return;
    nx_net n;
    nx_core_net_get(i, &n);
    NetworkEditState e;
    e.name = take(n.name);
    e.servers = split_lines(n.servers);
    e.autojoin.clear();
    for (const std::string& l : split_lines(n.autojoin)) {
        const auto sp = l.find(' ');
        e.autojoin.push_back({l.substr(0, sp), sp == std::string::npos ? "" : l.substr(sp + 1)});
    }
    e.commands = split_lines(n.commands);
    e.selected_only = n.cycle == 0;
    e.autoconnect = n.auto_connect != 0;
    e.bypass_proxy = n.proxy == 0;
    e.ssl = n.ssl != 0;
    e.invalid_certs = n.allow_invalid != 0;
    e.global_info = n.use_global != 0;
    e.nick = take(n.nick); e.nick2 = take(n.nick2); e.real = take(n.real); e.user = take(n.user);
    e.password = take(n.pass);
    e.charset = take(n.encoding);
    int logins = 0;
    for (const char* const* p = nx_core_login_names(); p[logins]; ++logins) if (logins == n.login) e.login = p[logins];
    nx_core_net_free(&n);
    w().ne = std::move(e);
    w().ne_net = i;
    w().netedit = true;
}

/// Edit Network applies as you go, as HexChat's does.
void netedit_store() {
    if (w().ne_net < 0) return;
    const NetworkEditState& e = w().ne;
    nx_net old;
    nx_core_net_get(w().ne_net, &old);
    std::vector<std::string> join;
    for (const auto& r : e.autojoin) if (!r[0].empty()) join.push_back(r[1].empty() ? r[0] : r[0] + " " + r[1]);
    std::string servers = join_lines(e.servers), joins = join_lines(join), commands = join_lines(e.commands);
    std::string name = e.name, nick = e.nick, nick2 = e.nick2, user = e.user, real = e.real, pass = e.password, enc = e.charset;
    nx_net n = old;
    n.name = name.data(); n.nick = nick.data(); n.nick2 = nick2.data(); n.user = user.data(); n.real = real.data();
    n.pass = pass.data(); n.encoding = enc.data(); n.servers = servers.data(); n.autojoin = joins.data(); n.commands = commands.data();
    n.cycle = !e.selected_only; n.auto_connect = e.autoconnect; n.proxy = !e.bypass_proxy; n.ssl = e.ssl;
    n.allow_invalid = e.invalid_certs; n.use_global = e.global_info;
    for (int i = 0; nx_core_login_names()[i]; ++i) if (e.login == nx_core_login_names()[i]) n.login = i;
    nx_core_net_set(w().ne_net, &n);
    nx_core_net_free(&old);
}

int netedit_rows() {
    const NetworkEditState& e = w().ne;
    return static_cast<int>(e.tab == 0 ? e.servers.size() : e.tab == 1 ? e.autojoin.size() : e.commands.size());
}

std::string& netedit_cell(int row, int col) {
    NetworkEditState& e = w().ne;
    const auto r = static_cast<std::size_t>(row);
    return e.tab == 0 ? e.servers[r] : e.tab == 1 ? e.autojoin[r][static_cast<std::size_t>(col)] : e.commands[r];
}

void App::netlist_click(const msg::Click& c) {
    NetworkListState& l = w().nl;
    NetworkEditState& e = w().ne;
    if (const int i = which(c.node, "nl-net", l.networks.size()); i >= 0) {
        entry_commit();
        l.selected = i;
        if (c.count >= 2) netlist_connect();
    } else if (const int b = which(c.node, "nl-btn", 6); b >= 0) {
        entry_commit();
        const int at = netlist_picked();
        if (b == 0) {
            l.filter.clear();
            l.favourites_only = false;
            const int made = nx_core_net_add("New Network");
            netlist_fill();
            for (std::size_t k = 0; k < w().nl_index.size(); ++k) if (w().nl_index[k] == made) l.selected = static_cast<int>(k);
            l.edit_row = l.selected;
            l.edit_text = "New Network";
            keep_in_view(l.scroll, l.selected, static_cast<int>(l.networks.size()));
            entry_focus("nl-net-edit", 0, true);
        } else if (b == 1 && at >= 0) {
            state().questions.push_back({.kind = Question::yes_no, .text = "Really remove network \"" + l.networks[static_cast<std::size_t>(l.selected)] + "\" and all its servers?",
                                         .then = [at](bool ok, const std::string&) { if (ok) { nx_core_net_remove(at); netlist_fill(); } }});
        } else if (b == 2) netedit_open(at);
        else if (b == 3) { nx_core_net_sort(); netlist_fill(); }
        else if (b == 4 && at >= 0) {
            nx_net n;
            nx_core_net_get(at, &n);
            n.favorite = !n.favorite;
            nx_core_net_set(at, &n);
            nx_core_net_free(&n);
            netlist_fill();
        } else if (b == 5) state().open_bouncer = true;
    } else if (c.node == node_id("nl-skip")) { l.skip = !l.skip; nx_core_slist_skip_set(l.skip); }
    else if (c.node == node_id("nl-fav")) { l.favourites_only = !l.favourites_only; netlist_fill(); }
    else if (c.node == node_id("nl-connect")) { entry_commit(); netlist_connect(); }
    else if (c.node == node_id("nl-close")) { entry_commit(); w().netlist = false; }
    else if (const int t = which(c.node, "ne-tab", 3); t >= 0) { entry_commit(); e.tab = t; e.selected = 0; }
    else if (const int r = which(c.node, "ne-list", static_cast<std::size_t>(netedit_rows())); r >= 0) {
        if (c.count >= 2) netedit_edit_cell(r, 0);
        else { entry_commit(); e.selected = r; }
    } else if (const int b2 = which(c.node, "ne-btn", 3); b2 >= 0) {
        entry_commit();
        if (b2 == 0) {
            if (e.tab == 0) e.servers.emplace_back("newserver/6697");
            else if (e.tab == 1) e.autojoin.push_back({"#channel", ""});
            else e.commands.emplace_back("ECHO hello");
            netedit_edit_cell(netedit_rows() - 1, 0);
        } else if (b2 == 1 && e.selected >= 0 && e.selected < netedit_rows()) {
            const auto at = static_cast<std::ptrdiff_t>(e.selected);
            if (e.tab == 0) e.servers.erase(e.servers.begin() + at);
            else if (e.tab == 1) e.autojoin.erase(e.autojoin.begin() + at);
            else e.commands.erase(e.commands.begin() + at);
            e.selected = std::max(0, std::min(e.selected, netedit_rows() - 1));
            netedit_store();
        } else if (b2 == 2) netedit_edit_cell(e.selected, 0);
    } else if (const int k = which(c.node, "ne-check", 6); k >= 0) {
        bool* f[] = {&e.selected_only, &e.autoconnect, &e.bypass_proxy, &e.ssl, &e.invalid_certs, &e.global_info};
        *f[k] = !*f[k];
        netedit_store();
    } else if (c.node == node_id("ne-login")) {
        const char* const* n = nx_core_login_names();
        std::vector<std::string> names;
        for (int i = 0; n[i]; ++i) names.emplace_back(n[i]);
        open_drop(netedit_window, anchor_of({.node = c.node, .count = 1, .local = c.local}), 324, names, e.login,
                  [names](int i) { w().ne.login = names[static_cast<std::size_t>(i)]; netedit_store(); });
    } else if (c.node == node_id("ne-charset")) {
        open_drop(netedit_window, anchor_of({.node = c.node, .count = 1, .local = c.local}), 324, {std::begin(charsets), std::end(charsets)}, e.charset,
                  [](int i) { w().ne.charset = charsets[i]; netedit_store(); });
    } else if (c.node == node_id("ne-close")) (void)handle(msg::Close{netedit_window});
}

}  // namespace nx::gui
