// SPDX-License-Identifier: MIT
// palette.cpp: go to, every command, themes, picking a message to answer

#include "ui.hpp"

namespace nx::tui {

void Ui::open_theme_picker() {
    // The switcher over maya's schemes, live: moving through it shows
    // each theme at once; Enter keeps it, Esc goes back.
    std::vector<ChanEntry> e;
    std::vector<std::string> nets_;
    e.push_back({0, "native", ChanKind::Other});
    nets_.push_back("the terminal's colours");
    std::uintptr_t now = 0;
    for (std::size_t i = 0; i < std::size(maya::theme::schemes); ++i) {
        e.push_back({i + 1, maya::theme::schemes[i].name, ChanKind::Other});
        nets_.push_back("");
        if (theme_name == maya::theme::schemes[i].name) now = i + 1;
    }
    picking_theme = true;
    palette_open = false;
    picking_reply = false;
    picking_emoji = false;
    switcher.title = "Theme";
    // each scheme's own colours: its background with its accent, primary
    // and text on it (the schemes are in the maya table: literal colours)
    switcher.swatch = [](std::uintptr_t k) -> Rich {
        if (k == 0) return Rich{};
        const maya::Theme& th = *maya::theme::schemes[k - 1].theme;
        const maya::Color bg = th.background;
        Rich r;
        for (const maya::LitColor* c : {&th.accent, &th.primary, &th.success, &th.warning, &th.text})
            r.append("●", Style{}.with_fg(maya::Color{*c}).with_bg(bg));
        r.append(" ", Style{}.with_bg(bg));
        return r;
    };
    theme_before = theme_name;
    switcher.open(std::move(e), std::move(nets_));
    switcher.select_key(now);
}

// what the switcher was opened for decides what a pick does
void Ui::switcher_done(Switcher::Outcome o) {
    if (o == Switcher::Outcome::Picked) {
        if (picking_theme) set_theme(theme_of(*switcher.picked()));     // keep it (saved)
        else if (palette_open) { palette_open = false; palette_pick(*switcher.picked()); }
        else if (picking_reply) { picking_reply = false; reply_pick_done(*switcher.picked()); }
        else if (picking_emoji) {
            picking_emoji = false;
            // on the message, or off it if it's ours already
            if (const auto i = *switcher.picked(); i < std::size(kReactions)) nx_core_react(core_key(cur), react_to.c_str(), kReactions[i].emoji);
        }
        else switch_to(*switcher.picked());
    } else if (picking_theme) {
        if (o == Switcher::Outcome::Cancelled) set_theme(theme_before, false);   // back
        else if (auto c = switcher.current()) set_theme(theme_of(*c), false);   // preview
    } else if (o == Switcher::Outcome::Cancelled) {
        picking_reply = false;
        picking_emoji = false;
    }
}

void Ui::open_reply_picker(nx_key k, bool react) {
    if (react && !nx_core_pref_int("gui_reactions")) { flash("reactions are turned off (Preferences)"); return; }
    std::vector<ChanEntry> e;
    std::vector<std::string> right;
    reply_ids.clear();
    const char *id = nullptr, *line = nullptr;
    for (int i = 0; i < 100 && nx_core_reply_recent(k, i, &id, &line); ++i) {
        std::string l = line ? line : "";
        const auto tab = l.find('\t');
        const std::string nick = tab == std::string::npos ? "" : l.substr(0, tab);
        const std::string text = tab == std::string::npos ? l : l.substr(tab + 1);
        reply_ids.emplace_back(id);
        e.push_back({reply_ids.size() - 1, nick + ": " + text, ChanKind::Other});
        right.push_back("");
    }
    if (e.empty()) { flash(react ? "nothing here to react to yet" : "nothing here to reply to yet"); return; }
    picking_theme = false;
    palette_open = false;
    picking_reply = true;
    picking_react = react;
    picking_emoji = false;
    switcher.swatch = nullptr;
    switcher.title = react ? "React to" : "Reply to";
    switcher.open(std::move(e), std::move(right));
}

void Ui::reply_pick_done(std::uintptr_t i) {
    if (i >= reply_ids.size()) return;
    if (picking_react) open_emoji_picker(reply_ids[i]);
    else set_reply(cur, reply_ids[i]);
}

void Ui::open_emoji_picker(std::string msgid) {
    std::vector<ChanEntry> e;
    std::vector<std::string> right;
    for (std::size_t i = 0; i < std::size(kReactions); ++i) {
        e.push_back({i, std::string(kReactions[i].emoji) + "  " + kReactions[i].name, ChanKind::Other});
        right.push_back("");
    }
    react_to = std::move(msgid);
    picking_theme = false;
    palette_open = false;
    picking_reply = picking_react = false;
    picking_emoji = true;
    switcher.swatch = nullptr;
    switcher.title = "React with";
    switcher.open(std::move(e), std::move(right));
}

void Ui::set_reply(nx_key k, std::string msgid) {
    if (Buffer* b = buf(k)) { b->reply_to = std::move(msgid); focus = Pane::Input; dirty = true; }
}

// the bar's text ("" = not replying)
std::string Ui::reply_bar() {
    Buffer* b = current();
    if (!b || b->reply_to.empty()) return {};
    const char* l = nx_core_reply_lookup(core_key(cur), b->reply_to.c_str());
    std::string s = l ? l : "";
    const auto tab = s.find('\t');
    if (tab == std::string::npos) return "an earlier message";
    return s.substr(0, tab) + ": " + s.substr(tab + 1);
}

std::string Ui::theme_of(std::uintptr_t k) const {
    return k == 0 ? std::string("native") : std::string(maya::theme::schemes[k - 1].name);
}

void Ui::open_switcher() {
    std::vector<std::string> nn;
    for (auto& e : entries()) {
        const Buffer* b = buf(e.key);
        auto it = b ? nets.find(b->net) : nets.end();
        nn.push_back(it == nets.end() ? "" : it->second.name);
    }
    picking_theme = false;
    palette_open = false;
    picking_reply = false;
    picking_emoji = false;
    switcher.swatch = nullptr;
    switcher.title = "Go to";
    switcher.open(entries(), std::move(nn));
}

void Ui::open_palette() {
    build_menubar();
    std::vector<ChanEntry> e;
    std::vector<std::string> right;
    // menu actions, "Menu › Item"
    std::function<void(const std::string&, const std::vector<MenuItem>&)> walk =
        [&](const std::string& path, const std::vector<MenuItem>& items) {
            for (const auto& it : items) {
                if (it.label.empty()) continue;
                if (!it.sub.empty()) { walk(path + it.label + " › ", it.sub); continue; }
                if (it.action <= A_None || !it.enabled) continue;
                std::string label = it.label;
                if (label.size() > 3 && label.compare(label.size() - 3, 3, "…") == 0) label.erase(label.size() - 3);
                e.push_back({kPalAction + static_cast<std::uintptr_t>(it.action), path + label, ChanKind::Other});
                right.push_back(it.hint);
            }
        };
    for (const auto& m : menubar.entries()) walk(m.title + " › ", m.items);
    // tabs
    for (auto& en : entries()) {
        const Buffer* b = buf(en.key);
        auto it = b ? nets.find(b->net) : nets.end();
        e.push_back(en);
        right.push_back(it == nets.end() ? "" : "tab · " + it->second.name);
    }
    // /commands
    palette_cmds.clear();
    if (nx_cmd_list* l = nx_core_cmd_suggest(core_key(cur), std::string(1, nx_core_cmd_char()).c_str(), 1)) {
        for (int i = 0; i < l->n; ++i) {
            palette_cmds.push_back(l->items[i].insert);
            e.push_back({kPalCmd + palette_cmds.size() - 1, l->items[i].name, ChanKind::Other});
            right.push_back(l->items[i].desc);
        }
        nx_cmd_list_free(l);
    }
    picking_theme = false;
    palette_open = true;
    picking_reply = false;
    picking_emoji = false;
    switcher.swatch = nullptr;
    switcher.title = "Command Palette";
    switcher.open(std::move(e), std::move(right));
}

void Ui::palette_pick(std::uintptr_t k) {
    if (k >= kPalCmd) {
        const std::size_t i = static_cast<std::size_t>(k - kPalCmd);
        if (i < palette_cmds.size()) {
            std::string ins = palette_cmds[i];
            for (char& c : ins) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            input.set(std::string(1, nx_core_cmd_char()) + ins + " ");
            focus = Pane::Input;
            refresh_cmdpopup();
        }
    } else if (k >= kPalAction) {
        act(static_cast<int>(k - kPalAction));
    } else {
        switch_to(k);
    }
}

}  // namespace nx::tui
