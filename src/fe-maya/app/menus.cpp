// SPDX-License-Identifier: MIT
// menus.cpp: the menu bar, the right-click menus, and what an item does

#include "lists.h"
#include "ui.hpp"

namespace nx::tui {

void Ui::build_menubar() {
    auto chk = [](bool on) { return on ? 1 : 0; };
    menubar.set({
        {"nexchat", {
            {"Network List…", "^S", A_NetList},
            {"Preferences…", "", A_Prefs},
            MenuItem::sep(),
            {"Quit", "^Q", A_Quit},
        }},
        {"View", {
            {"Menu Bar", "", A_ToggleMenu, chk(show_menu)},
            {"Topic Bar", "", A_ToggleTopic, chk(show_topic)},
            {"Channel Tree", "", A_ToggleTree, chk(layout.show_tree)},
            {"User List", "^L", A_ToggleUsers, chk(layout.show_users)},
            {"Timestamps", "", A_ToggleStamps, chk(chat_style.show_stamp)},
            MenuItem::sep(),
            {"Chat", "", A_None, -1, true, chat_view_items()},
            {"Narrow Terminal", "", A_None, -1, true, narrow_items()},
            {"Theme", "", A_None, -1, true, theme_items()},
        }},
        {"Server", {
            {"Disconnect", "", A_Disconnect},
            {"Reconnect", "", A_Reconnect},
            {"Join a Channel…", "", A_Join},
            {"Channel List", "", A_ChanList},
            {"Bouncer…", "", A_Bouncer},
            MenuItem::sep(),
            {"Marked Away", "", A_Away, chk(cur_net() && cur_net()->away)},
            {"Change Nick…", "", A_Nick},
            MenuItem::sep(),
            {"Reply to a Message…", "Alt-R", A_Reply},
            {"React to a Message…", "Alt-E", A_React},
        }},
        {"Window", {
            {"Go to…", "^G", A_GoTo},
            {"Command Palette…", "^P", A_Palette},
            {"Previous", "Alt-←", A_Prev},
            {"Next", "Alt-→", A_Next},
            {"Next Active", "Alt-A", A_NextActive},
            MenuItem::sep(),
            {"Ban List", "", A_BanList},
            {"Channel List", "", A_ChanList},
            {"File Transfers", "", A_Transfers},
            {"Friends List", "", A_FriendsList},
            {"Ignore List", "", A_IgnoreList},
            {"Mentions", "", A_Mentions},
            {"Plugins and Scripts", "", A_Plugins},
            {"Raw Log", "", A_RawLog},
            {"URL Grabber", "", A_UrlGrabber},
            MenuItem::sep(),
            {"Search…", "^F", A_Search},
            {"Copy Selection", "", A_Copy},
            {"Move to Marker Line", "Alt-J", A_JumpUnread},
            {"Reset Marker Line", "", A_ResetMarker},
            {"Clear Text", "", A_ClearText},
            MenuItem::sep(),
            {"Close", "^W", A_Close},
        }},
        {"Help", {
            {"Keyboard Shortcuts", "F1", A_Keys},
            {"About", "", A_About},
        }},
    });
    auto bar = menubar.entries();
    add_plugin_menus(bar);
    menubar.set(std::move(bar));
}

// /MENU items from scripts: "Window/Thing" goes into Window, a new
// top-level name becomes its own menu, deeper paths nest
void Ui::add_plugin_menus(std::vector<MenuBar::Entry>& bar) {
    const std::size_t help_at = bar.empty() ? 0 : bar.size() - 1;   // new menus go before Help
    auto strip = [](std::string s) { s.erase(std::remove(s.begin(), s.end(), '_'), s.end()); return s; };
    for (int i = 0;; ++i) {
        const char *path = nullptr, *cmd = nullptr;
        int state = -1, enabled = 1;
        if (!nx_core_plugin_menu_get(i, &path, &cmd, &state, &enabled)) break;
        std::vector<std::string> parts;
        for (std::string_view p = path; !p.empty();) {
            const auto s = p.find('/');
            parts.push_back(strip(std::string(p.substr(0, s))));
            if (s == std::string_view::npos) break;
            p.remove_prefix(s + 1);
        }
        if (parts.empty()) continue;
        // the top level: an existing menu or a new one
        auto it = std::find_if(bar.begin(), bar.end(), [&](const MenuBar::Entry& e) { return e.title == parts[0]; });
        if (it == bar.end()) {
            it = bar.insert(bar.begin() + static_cast<long>(std::min(help_at, bar.size())), MenuBar::Entry{parts[0], {}});
        }
        if (parts.size() == 1) continue;   // just the menu itself
        std::vector<MenuItem>* level = &it->items;
        for (std::size_t d = 1; d + 1 < parts.size(); ++d) {
            auto sub = std::find_if(level->begin(), level->end(), [&](const MenuItem& m) { return m.label == parts[d]; });
            if (sub == level->end()) { level->push_back({parts[d], "", A_None}); sub = level->end() - 1; }
            level = &sub->sub;
        }
        const std::string& leaf = parts.back();
        if (leaf == "-") { level->push_back(MenuItem::sep()); continue; }
        // an item with no command is a submenu its children fill
        if (!*cmd && state < 0) {
            if (std::none_of(level->begin(), level->end(), [&](const MenuItem& m) { return m.label == leaf; }))
                level->push_back({leaf, "", A_None});
            continue;
        }
        level->push_back({leaf, "", A_PluginMenuBase + i, state, enabled != 0});
    }
}

bool Ui::view_pref_on(const ViewPref& p) const {
    return p.conf ? nx_core_pref_int(p.key) != 0 : tui_flag(p.key, p.def);
}

// View › Chat: every look-of-the-chat toggle Preferences has
std::vector<MenuItem> Ui::chat_view_items() {
    std::vector<MenuItem> t;
    for (int i = 0; i < static_cast<int>(std::size(kViewPrefs)); ++i) {
        if (i == 4) t.push_back(MenuItem::sep());
        t.push_back({kViewPrefs[i].label, "", A_ViewPrefBase + i, view_pref_on(kViewPrefs[i]) ? 1 : 0});
    }
    return t;
}

// View › Narrow Terminal: when the chat goes one column, and its look
std::vector<MenuItem> Ui::narrow_items() {
    std::vector<MenuItem> t;
    for (int i = 0; i < static_cast<int>(std::size(kOneColWidths)); ++i) {
        const int c = kOneColWidths[i];
        t.push_back({c ? "One Column Below " + std::to_string(c) : std::string("Never One Column"), "",
                     A_OneColBase + i, chat_style.single_col_below == c ? 1 : 0});
    }
    t.push_back(MenuItem::sep());
    t.push_back({"Nick and Time Above the Text", "", A_NarrowStacked,
                 chat_style.one_col == ChatStyle::OneCol::Stacked ? 1 : 0});
    t.push_back({"Blank Line Between People", "", A_NarrowGaps, chat_style.head_gaps ? 1 : 0});
    return t;
}

std::vector<MenuItem> Ui::theme_items() {
    std::vector<MenuItem> t;
    t.push_back({"native (the terminal's)", "", A_ThemeNative, theme_name == "native" ? 1 : 0});
    t.push_back({"Choose a scheme…", "", A_Theme});
    return t;
}

// popup.conf labels: "_Op~icon~" → "Op" (a mnemonic, an icon name)
std::string Ui::popup_label(std::string_view s) {
    if (auto t = s.find('~'); t != std::string_view::npos) s = s.substr(0, t);
    std::string out;
    for (char c : s) if (c != '_') out += c;
    return out;
}

void Ui::open_nick_menu(nx_key b, const std::string& nick, int x, int y) {
    std::vector<MenuItem> items;
    items.push_back({nick, "", A_None, -1, false});
    // what they say about themselves (draft/metadata-2): a name, pronouns, a status
    {
        const auto meta = [&](const char* key) {
            std::string v = nx_core_user_meta(b, nick.c_str(), key);
            if (v.size() > 60) {
                std::size_t n = 57;     // not inside a character
                while (n > 0 && (static_cast<unsigned char>(v[n]) & 0xC0) == 0x80) --n;
                v.resize(n);
                v += "…";
            }
            return v;
        };
        std::string about = meta("display-name");
        if (const std::string p = meta("pronouns"); !p.empty()) about += (about.empty() ? "" : " ") + ("(" + p + ")");
        if (!about.empty()) items.push_back({about, "", A_None, -1, false});
        if (const std::string st = meta("status"); !st.empty()) items.push_back({st, "", A_None, -1, false});
        if (std::string_view{nx_core_user_meta(b, nick.c_str(), "avatar")}.starts_with("http"))
            items.push_back({"View Avatar", "", A_NickAvatar});
    }
    items.push_back(MenuItem::sep());
    items.push_back({"Insert in Input", "", A_NickInsert});
    items.push_back({"Copy Nick", "", A_NickCopy});
    // answer their last message here (+draft/reply)
    if (nx_core_pref_int("gui_replies")) items.push_back({"Reply", "", A_NickReply});
    // an emoji on it (+draft/react)
    if (nx_core_pref_int("gui_reactions")) {
        std::vector<MenuItem> with;
        for (int i = 0; i < static_cast<int>(std::size(kReactions)); ++i)
            with.push_back({std::string(kReactions[i].emoji) + "  " + kReactions[i].name, "", A_NickReactBase + i});
        items.push_back({"React", "", A_None, -1, true, std::move(with)});
    }
    items.push_back(MenuItem::sep());
    // popup.conf, the GUI's nick menu (SUB / ENDSUB / SEP / TOGGLE)
    std::vector<std::vector<MenuItem>*> stack{&items};
    const int n = nx_core_popup_count();
    for (int i = 0; i < n; ++i) {
        const char *name, *cmd;
        nx_core_popup_get(i, &name, &cmd);
        std::string nm = name;
        if (!strncasecmp(name, "SUB", 3) && nm.size() == 3) {
            stack.back()->push_back({popup_label(cmd), "", A_None});
            stack.push_back(&stack.back()->back().sub);
        } else if (!strncasecmp(name, "ENDSUB", 6)) {
            if (stack.size() > 1) stack.pop_back();
        } else if (!strncasecmp(name, "SEP", 3)) {
            stack.back()->push_back(MenuItem::sep());
        } else if (!strncasecmp(name, "TOGGLE", 6)) {
            continue;   // a pref toggle; not in a TUI nick menu
        } else if (!std::strcmp(cmd, "ignore %s!*@* ALL")
                   && nx_core_ignored((nick + "!*@*").c_str())) {
            // the default Ignore item, already ignored: undo it
            stack.back()->push_back({"Unignore", "", A_NickUnignore});
        } else {
            stack.back()->push_back({popup_label(nm), "", A_NickPopupBase + i});
        }
    }
    // no submenu left empty, no separator first/last/doubled
    tidy(items);
    ctx_kind = 1; ctx_word = nick; ctx_buf = b;
    ctx.open(std::move(items), x, y);
}

void Ui::tidy(std::vector<MenuItem>& v) {
    for (auto& it : v) if (!it.sub.empty()) tidy(it.sub);
    std::vector<MenuItem> out;
    for (auto& it : v) {
        if (it.is_sep() && (out.empty() || out.back().is_sep())) continue;
        out.push_back(std::move(it));
    }
    while (!out.empty() && out.back().is_sep()) out.pop_back();
    v = std::move(out);
}

void Ui::open_url_menu(const std::string& url, int x, int y) {
    ctx_kind = 2; ctx_word = url;
    std::vector<MenuItem> items{{url.size() > 40 ? url.substr(0, 39) + "…" : url, "", A_None, -1, false}, MenuItem::sep(),
                                {"Open Link in Browser", "", A_UrlOpen}, {"Copy Link Location", "", A_UrlCopy}};
    // an image link: look at it here (fetched only now, as the GUI's hover)
    if (nx_core_pref_int("gui_url_preview") && nx_core_url_is_image(url.c_str()))
        items.push_back({"Preview Image", "", A_UrlPreview});
    // urlhandlers.conf
    for (int i = 0; i < nx_list_count(NX_LIST_URLHANDLERS); ++i) {
        const char *name, *cmd;
        nx_list_get(NX_LIST_URLHANDLERS, i, &name, &cmd);
        if (*name && *cmd) items.push_back({popup_label(name), "", A_UrlHandlerBase + i});
    }
    ctx.open(std::move(items), x, y);
}

void Ui::open_chan_menu(const std::string& chan, int x, int y) {
    ctx_kind = 3; ctx_word = chan;
    ctx.open({{chan, "", A_None, -1, false}, MenuItem::sep(),
              {"Join Channel", "", A_ChanJoin}, {"Copy Channel Name", "", A_ChanCopy}}, x, y);
}

void Ui::open_tree_menu(nx_key k, int x, int y) {
    Buffer* b = buf(k);
    if (!b) return;
    ctx_kind = 4; ctx_buf = k;
    std::vector<MenuItem> items{{b->name, "", A_None, -1, false}, MenuItem::sep(), {"Go to", "", A_TreeFocus}};
    if (b->kind == ChanKind::Server) {
        items.push_back({"Collapse / Expand", "", A_TreeCollapse});
        items.push_back({"Reconnect", "", A_TreeReconnect});
        items.push_back({"Disconnect", "", A_TreeDisconnect});
    }
    items.push_back(MenuItem::sep());
    items.push_back({b->kind == ChanKind::Channel ? "Part and Close" : "Close", "", A_TreeClose});
    ctx.open(std::move(items), x, y);
}

void Ui::open_text_menu(int x, int y) {
    Buffer* b = current();
    ctx_kind = 5;
    ctx.open({{"Copy Selection", "", A_Copy, -1, b && b->view.has_selection()},
              {"Search…", "^F", A_Search}, {"Clear Text", "", A_ClearText},
              {"Reset Marker Line", "", A_ResetMarker}}, x, y);
}

void Ui::open_input_menu(int x, int y) {
    ctx_kind = 6;
    ctx.open({{"Copy Line", "", A_InputCopy, -1, !input.text().empty()},
              {"Cut Line", "", A_InputCut, -1, !input.text().empty()},
              {"Paste", "", A_InputPaste, -1, !clipboard.empty()},
              {"Clear", "", A_InputClear, -1, !input.text().empty()}}, x, y);
}

void Ui::act(int a) {
    Buffer* b = current();
    Network* n = cur_net();
    if (a >= A_ViewPrefBase && a < A_ViewPrefBase + static_cast<int>(std::size(kViewPrefs))) {
        const ViewPref& p = kViewPrefs[a - A_ViewPrefBase];
        const bool on = !view_pref_on(p);
        if (p.conf) nx_core_pref_set_int(p.key, on ? 1 : 0);
        else nx_core_tui_set(p.key, on ? "1" : "0");
        apply_prefs();
        return;
    }
    if (a >= A_OneColBase && a < A_OneColBase + static_cast<int>(std::size(kOneColWidths))) {
        nx_core_tui_set("one_column_below", std::to_string(kOneColWidths[a - A_OneColBase]).c_str());
        apply_prefs();
        return;
    }
    if (a >= A_PluginMenuBase) {
        nx_core_plugin_menu_run(cur, a - A_PluginMenuBase);
        build_menubar();   // a toggle's check moved
        return;
    }
    if (a >= A_UrlHandlerBase) {
        const char *name, *cmd;
        nx_list_get(NX_LIST_URLHANDLERS, a - A_UrlHandlerBase, &name, &cmd);
        nx_core_open_url_with(cmd, ctx_word.c_str());
        return;
    }
    if (a >= A_NickPopupBase) {
        const char *name, *cmd;
        nx_core_popup_get(a - A_NickPopupBase, &name, &cmd);
        nx_core_nick_command(ctx_buf ? ctx_buf : cur, cmd, ctx_word.c_str());
        return;
    }
    if (a >= A_NickReactBase && a < A_NickReactBase + static_cast<int>(std::size(kReactions))) {
        // their last message here
        nx_core_command(ctx_buf ? ctx_buf : cur, ("react " + ctx_word + " " + kReactions[a - A_NickReactBase].emoji).c_str());
        return;
    }
    switch (a) {
    case A_NickUnignore:
        nx_core_nick_command(ctx_buf ? ctx_buf : cur, "unignore %s!*@*", ctx_word.c_str());
        break;
    case A_Quit: nx_core_quit(); break;
    case A_NetList: netlist.open(); break;
    case A_Prefs: prefs.open(); break;
    case A_IgnoreList: people.open(PeopleList::Kind::Ignore); break;
    case A_FriendsList: people.open(PeopleList::Kind::Friends); break;
    case A_Transfers: transfers.open(); break;
    case A_Mentions: tools.open(Tools::Kind::Mentions); break;
    case A_Plugins: tools.open(Tools::Kind::Plugins); break;
    case A_UrlGrabber: tools.open(Tools::Kind::Urls); break;
    case A_BanList:
        if (b && b->kind == ChanKind::Channel && !is_own(cur)) tools.open(Tools::Kind::Bans, core_key(cur), b->name);
        else queue_dialog({0, "Ban List", "Bans belong to a channel: go to a channel's tab first.", "", nullptr, nullptr, nullptr, true});
        break;
    case A_Bouncer: bouncer.open(cur_net_index()); break;
    case A_RawLog: if (b) open_rawlog(b->net); break;
    case A_Disconnect: command("discon"); break;
    case A_Reconnect: command("reconnect"); break;
    case A_Close: if (b) close_buffer(cur); break;
    case A_Away: command(n && n->away ? "back" : "away"); break;
    case A_ChanList: command("list"); break;
    case A_Join: ask_command("Join a Channel", "Channel to join:", "#", "join "); break;
    case A_Nick: ask_command("Change Nick", "New nickname:", n ? n->nick : "", "nick "); break;
    case A_Topic: if (b) ask_command("Topic", "Topic for " + b->name + ":", b->topic, "topic "); break;
    case A_ToggleTree: layout.show_tree = !layout.show_tree; break;
    case A_ToggleUsers: layout.show_users = !layout.show_users; break;
    case A_ToggleTopic: show_topic = !show_topic; break;
    case A_ToggleMenu: show_menu = !show_menu; break;
    case A_ToggleStamps:
        chat_style.show_stamp = !chat_style.show_stamp;
        nx_core_pref_set_int("stamp_text", chat_style.show_stamp ? 1 : 0);
        break;
    case A_NarrowStacked:
        nx_core_tui_set("one_column_stacked", chat_style.one_col == ChatStyle::OneCol::Stacked ? "0" : "1");
        apply_prefs();
        break;
    case A_NarrowGaps:
        nx_core_tui_set("one_column_gaps", chat_style.head_gaps ? "0" : "1");
        apply_prefs();
        break;
    case A_ClearText: if (b) b->chat.clear(); break;
    case A_ResetMarker: if (b) b->chat.clear_marker(); break;
    case A_JumpUnread:
        if (b) {
            if (auto i = b->chat.marker_index(); i && *i < b->chat.size()) b->view.reveal(b->chat, b->chat[*i].id);
            else flash("nothing unread here");
        }
        break;
    case A_Copy: if (b) copy(b->view.selection_text(b->chat)); break;
    case A_Search: open_find(); break;
    case A_Prev: step_buffer(-1); break;
    case A_Next: step_buffer(+1); break;
    case A_NextActive: next_active(); break;
    case A_GoTo: open_switcher(); break;
    case A_Palette: open_palette(); break;
    case A_ThemeNative: set_theme("native"); break;
    case A_Theme: open_theme_picker(); break;
    case A_Keys: show_keys(); break;
    case A_About:
        queue_dialog({0, "About", "nexchat " NX_VERSION " — the terminal UI\nIRC, HexChat continued; drawn with maya.", ""});
        break;
    case A_NickQuery: command("query " + ctx_word); break;
    case A_NickWhois: command("whois " + ctx_word); break;
    case A_NickCopy: copy(ctx_word); break;
    case A_NickInsert: {
        std::string t = input.text();
        if (t.empty()) t = ctx_word + nx_core_pref_str("completion_suffix") + " ";
        else t += ctx_word + " ";
        input.set(t);
        focus = Pane::Input;
        break;
    }
    case A_UrlOpen: nx_core_open_url(ctx_word.c_str()); break;
    case A_UrlCopy: copy(ctx_word); break;
    case A_UrlPreview: open_preview(ctx_word); break;
    case A_ChanJoin: command("join " + ctx_word); break;
    case A_ChanCopy: copy(ctx_word); break;
    case A_TreeFocus: switch_to(ctx_buf); break;
    case A_TreeClose: close_buffer(ctx_buf); break;
    case A_TreeCollapse: tree.select_key(ctx_buf); tree.toggle_collapse(); break;
    case A_TreeDisconnect: nx_core_command(ctx_buf, "discon"); break;
    case A_TreeReconnect: nx_core_command(ctx_buf, "reconnect"); break;
    case A_InputCopy: copy(input.text()); break;
    case A_NickReply: nx_core_command(ctx_buf ? ctx_buf : cur, ("reply " + ctx_word).c_str()); break;
    // fetched only now, as an image link's preview
    case A_NickAvatar: open_preview(nx_core_user_meta(ctx_buf ? ctx_buf : cur, ctx_word.c_str(), "avatar")); break;
    case A_Reply: if (b) open_reply_picker(core_key(cur)); break;
    case A_React: if (b) open_reply_picker(core_key(cur), true); break;
    case A_InputCut: copy(input.text()); input.clear(); break;
    case A_InputPaste: input.paste(clipboard); break;
    case A_InputClear: input.clear(); break;
    default: break;
    }
    build_menubar();
    dirty = true;
}

}  // namespace nx::tui
