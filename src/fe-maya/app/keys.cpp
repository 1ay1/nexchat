// keys.cpp: keys, keybindings.conf, and sending a line

#include "ui.hpp"

namespace nx::tui {

void Ui::show_keys() {
    // inside tmux (or screen) the Alt keys may be the multiplexer's: say so first
    const bool muxed = std::getenv("TMUX") || std::getenv("STY");
    const std::string head = muxed ? "In tmux? It may keep Alt-keys for itself: Ctrl-X then the key does "
                                     "the same here (Ctrl-X 1 = Alt-1, Ctrl-X → = Alt-→).\n\n"
                                   : "";
    // one key per line: reads the same at any width (the dialog wraps
    // and scrolls)
    queue_dialog({0, "Keyboard Shortcuts", head +
        "Alt-1…9         buffer N\n"
        "Alt-←/→         previous / next buffer (also Ctrl-PgUp/PgDn)\n"
        "Alt-A           next active buffer\n"
        "Ctrl-G          go to…\n"
        "Ctrl-P          every command\n"
        "PgUp/PgDn       scroll\n"
        "Ctrl-Home/End   top / bottom\n"
        "Tab             complete\n"
        "Ctrl-L          user list\n"
        "Ctrl-F          find (↑↓/Enter older/newer, Alt-C case, Alt-R regex, Alt-A all)\n"
        "Alt-R           reply to a message\n"
        "Alt-E           react to a message (an emoji on it)\n"
        "Alt-J           move to the marker line (the first unread)\n"
        "Ctrl-B/I/U/R/O  bold / italic / underline / reverse / reset\n"
        "Ctrl-K          colour\n"
        "Alt-K / Alt-U   kill to end / to start (readline's ^K ^U)\n"
        "F2 / F3         focus tree / users\n"
        "F10             menu\n"
        "Esc             back\n"
        "Ctrl-W          close buffer\n"
        "Ctrl-Q          quit\n"
        "Ctrl-X <key>    the Alt key, for when tmux or the window "
        "manager takes Alt (Ctrl-X 1 = Alt-1, Ctrl-X → = Alt-→)\n"
        "\n"
        "Mouse: click, right-click menus, wheel, drag to select (copies), "
        "drag the │ dividers, middle-click pastes.", ""});
}

// tui.conf leader= a letter for Ctrl-letter (x by default), or "none"
char32_t Ui::leader_char() const {
    const char* v = nx_core_tui_get("leader");
    if (!v || !*v) return 'x';
    if (!strcasecmp(v, "none") || !strcmp(v, "0")) return 0;
    const char l = static_cast<char>(std::tolower(static_cast<unsigned char>(v[0])));
    return l >= 'a' && l <= 'z' ? static_cast<char32_t>(l) : 'x';
}

void Ui::key(const maya::KeyEvent& k_in) {
    // The leader key (Ctrl-X, or tui.conf leader=): the next key acts as
    // if Alt were held. tmux, screen and window managers often take the
    // Alt keys (Alt-1…9, Alt-arrows); "Ctrl-X 1" still gets there.
    maya::KeyEvent k = k_in;
    {
        const auto* lc = std::get_if<maya::CharKey>(&k_in.key);
        if (leader_armed) {
            leader_armed = false;
            flash("");
            const auto* lsk = std::get_if<SpecialKey>(&k_in.key);
            if (lsk && *lsk == SpecialKey::Escape) return;               // changed your mind
            if (lc && k_in.mods.ctrl && lc->codepoint == leader_char()) {
                // twice: the key itself, for whatever else wants it
            } else {
                k.mods.alt = true;
            }
        } else if (lc && k_in.mods.ctrl && !k_in.mods.alt && leader_char() && lc->codepoint == leader_char()
                   && !dialog.is_open() && !user_bound(k_in)) {
            leader_armed = true;
            flash(std::string("Ctrl-") + static_cast<char>(std::toupper(static_cast<int>(leader_char())))
                  + " … (a key, as with Alt; Esc: never mind)");
            dirty = true;
            return;
        }
    }
    const auto* sk = std::get_if<SpecialKey>(&k.key);
    const auto* ck = std::get_if<maya::CharKey>(&k.key);
    const char32_t c = ck ? ck->codepoint : 0;
    Buffer* b = current();

    if (dialog.is_open()) {
        const auto o = dialog.key(k);
        if (o != Dialog::Outcome::Open) dialog_done(o);
        return;
    }
    if (preview.open) {
        // Enter opens it in the browser, anything else closes the card
        if (sk && *sk == SpecialKey::Enter) nx_core_open_url(preview.url.c_str());
        preview.open = false;
        dirty = true;
        return;
    }
    if (netlist.is_open()) {
        netlist.key(k);
        if (!netlist.flash.empty()) { flash(netlist.flash); netlist.flash.clear(); }
        if (netlist.bouncer_from != -2) { bouncer.open(netlist.bouncer_from); netlist.bouncer_from = -2; }
        return;
    }
    if (prefs.is_open()) { prefs.key(k); after_prefs(); return; }
    if (chanlist.is_open()) { chanlist.key(k); return; }
    if (people.is_open()) { people.key(k); return; }
    if (transfers.is_open()) { transfers.key(k); return; }
    if (tools.is_open()) { tools.key(k); after_tools(); return; }
    if (bouncer.is_open()) { bouncer.key(k); return; }
    if (ctx.is_open()) {
        if (ctx.key(k) == Menu::Outcome::Activated) act(ctx.activated());
        return;
    }
    if (menubar.is_open()) {
        if (menubar.key(k) == Menu::Outcome::Activated) act(menubar.activated());
        return;
    }
    if (switcher.is_open()) {
        switcher_done(switcher.key(k));
        return;
    }

    // global keys
    if (find_open && find_key(k)) return;
    if (focus == Pane::Input && cmdpop_key(k)) return;
    if (focus == Pane::Input && keybinding(k)) { refresh_cmdpopup(); return; }
    if (ck && k.mods.ctrl && !k.mods.alt) {
        switch (c) {
        case 'q': nx_core_quit(); return;
        case 's': netlist.open(); return;
        case 'f': open_find(); return;
        case 'p': open_palette(); return;
        case 'g': open_switcher(); return;
        case 'l': layout.show_users = !layout.show_users; build_menubar(); return;
        case 'w': if (b) close_buffer(cur); return;
        case 'c':
            if (b && b->view.has_selection()) { copy(b->view.selection_text(b->chat)); b->view.select_clear(); }
            else if (!input.text().empty()) input.clear();
            return;
        // the GUI's formatting keys
        case 'b': input.paste("\002"); return;
        case 'k': input.paste("\003"); return;
        case 'i': input.paste("\035"); return;
        case 'u': input.paste("\037"); return;
        case 'r': input.paste("\026"); return;
        case 'o': input.paste("\017"); return;
        default: break;
        }
    }
    if (ck && k.mods.alt && !k.mods.ctrl) {
        if (c >= '1' && c <= '9') {
            auto o = ordered();
            const std::size_t i = static_cast<std::size_t>(c - '1');
            if (i < o.size()) switch_to(o[i]);
            return;
        }
        if (c == '0') { auto o = ordered(); if (o.size() >= 10) switch_to(o[9]); return; }
        if (c == 'a') { next_active(); return; }
        if (c == 'k') { input.key(maya::KeyEvent{maya::CharKey{'k'}, {.ctrl = true}, ""}); return; }
        if (c == 'u') { input.key(maya::KeyEvent{maya::CharKey{'u'}, {.ctrl = true}, ""}); return; }
        if (c == 'f') { menubar.open(0); return; }
        if (c == 'v') { menubar.open(1); return; }
        if (c == 's') { menubar.open(2); return; }
        if (c == 'w') { menubar.open(3); return; }
        // Help is last (a script's menu can sit before it)
        if (c == 'h') { menubar.open(static_cast<int>(menubar.entries().size()) - 1); return; }
        if (c == 'r') { if (b) open_reply_picker(core_key(cur)); return; }
        if (c == 'e') { if (b) open_reply_picker(core_key(cur), true); return; }
        if (c == 'j') { act(A_JumpUnread); return; }
    }
    if (sk) {
        switch (*sk) {
        case SpecialKey::F1: show_keys(); return;
        case SpecialKey::F10: build_menubar(); menubar.open(0); return;
        case SpecialKey::F2:
            if (layout.tabs()) { open_switcher(); return; }     // no tree to focus: Go to…
            focus = Pane::Tree; tree.select_key(cur); return;
        case SpecialKey::F3: focus = Pane::Users; return;
        case SpecialKey::Escape:
            if (b && b->view.has_selection()) b->view.select_clear();
            else if (b && !b->reply_to.empty() && focus == Pane::Input) b->reply_to.clear();   // not replying any more
            focus = Pane::Input;
            return;
        case SpecialKey::PageUp:
            if (k.mods.ctrl) step_buffer(-1);
            else if (k.mods.shift) users.move(-1);
            else if (b) b->view.page_up(b->chat);
            return;
        case SpecialKey::PageDown:
            if (k.mods.ctrl) step_buffer(+1);
            else if (k.mods.shift) users.move(+1);
            else if (b) b->view.page_down(b->chat);
            return;
        case SpecialKey::Home: if (k.mods.ctrl && b) { b->view.to_top(b->chat); return; } break;
        case SpecialKey::End:  if (k.mods.ctrl && b) { b->view.to_bottom(); return; } break;
        case SpecialKey::Left: case SpecialKey::Right:
            if (k.mods.alt) { step_buffer(*sk == SpecialKey::Left ? -1 : 1); return; }
            break;
        case SpecialKey::Up: case SpecialKey::Down:
            if (k.mods.alt) { step_buffer(*sk == SpecialKey::Up ? -1 : 1); return; }
            break;
        default: break;
        }
    }

    // the focused pane
    if (focus == Pane::Tree) {
        if (sk && (*sk == SpecialKey::Up || *sk == SpecialKey::Down)) { tree.move(*sk == SpecialKey::Up ? -1 : 1); return; }
        if (sk && *sk == SpecialKey::Enter) { if (auto s = tree.selected()) switch_to(*s); focus = Pane::Input; return; }
        if ((ck && c == ' ') || (sk && (*sk == SpecialKey::Left || *sk == SpecialKey::Right))) { tree.toggle_collapse(); return; }
        if (sk && *sk == SpecialKey::Delete) { if (auto s = tree.selected()) close_buffer(*s); return; }
    }
    if (focus == Pane::Users) {
        if (sk && (*sk == SpecialKey::Up || *sk == SpecialKey::Down)) { users.move(*sk == SpecialKey::Up ? -1 : 1); return; }
        if (sk && *sk == SpecialKey::Enter) {
            if (const UserEntry* u = users.selected()) nx_core_nick_command(cur, nx_core_ulist_doubleclick(), u->nick.c_str());
            return;
        }
        if (ck && !k.mods.ctrl && !k.mods.alt && c > ' ') { users.find(std::string(1, static_cast<char>(c))); return; }
    }

    // the input
    if (sk && *sk == SpecialKey::Enter) {
        // Shift+Enter (or Alt+Enter, where the terminal can't tell
        // Shift): a new line in the same message
        if (k.mods.shift || k.mods.alt) {
            focus = Pane::Input;
            input.newline();
            return;
        }
        submit();
        return;
    }
    focus = Pane::Input;
    input.key(k);
    refresh_cmdpopup();
}

// The GDK keyval name of a key as the file spells it ("Page_Up", "k").
std::string Ui::keyval_name(const maya::KeyEvent& k) {
    if (const auto* sk = std::get_if<SpecialKey>(&k.key)) {
        switch (*sk) {
        case SpecialKey::Up: return "Up";
        case SpecialKey::Down: return "Down";
        case SpecialKey::Left: return "Left";
        case SpecialKey::Right: return "Right";
        case SpecialKey::Home: return "Home";
        case SpecialKey::End: return "End";
        case SpecialKey::PageUp: return "Page_Up";
        case SpecialKey::PageDown: return "Page_Down";
        case SpecialKey::Tab: return "Tab";
        case SpecialKey::BackTab: return "ISO_Left_Tab";
        case SpecialKey::Backspace: return "BackSpace";
        case SpecialKey::Delete: return "Delete";
        case SpecialKey::Insert: return "Insert";
        case SpecialKey::Enter: return "Return";
        case SpecialKey::Escape: return "Escape";
        default: {
            const int f = static_cast<int>(*sk) - static_cast<int>(SpecialKey::F1);
            if (f >= 0 && f < 12) return "F" + std::to_string(f + 1);
            return {};
        }
        }
    }
    const auto* ck = std::get_if<maya::CharKey>(&k.key);
    if (!ck) return {};
    static const std::map<char32_t, const char*> punct = {
        {' ', "space"}, {'`', "grave"}, {'~', "asciitilde"}, {'-', "minus"}, {'=', "equal"},
        {'[', "bracketleft"}, {']', "bracketright"}, {'\\', "backslash"}, {';', "semicolon"},
        {'\'', "apostrophe"}, {',', "comma"}, {'.', "period"}, {'/', "slash"}, {'+', "plus"},
        {'!', "exclam"}, {'@', "at"}, {'#', "numbersign"}, {'$', "dollar"}, {'%', "percent"},
        {'^', "asciicircum"}, {'&', "ampersand"}, {'*', "asterisk"}, {'(', "parenleft"},
        {')', "parenright"}, {'_', "underscore"}, {'?', "question"}, {':', "colon"},
        {'"', "quotedbl"}, {'<', "less"}, {'>', "greater"}, {'{', "braceleft"}, {'}', "braceright"},
        {'|', "bar"}};
    if (auto it = punct.find(ck->codepoint); it != punct.end()) return it->second;
    if (ck->codepoint < 0x80) return std::string(1, static_cast<char>(ck->codepoint));
    return {};
}

void Ui::check_replace() {
    if (char* r = nx_core_replace(input.text().c_str())) {
        input.set(r);
        nx_core_gfree(r);
    }
}

// true: a binding took the key (the TUI's own handling doesn't run)
// a keybindings.conf entry for exactly this key (and its modifiers)
bool Ui::user_bound(const maya::KeyEvent& k) const {
    const std::string name = keyval_name(k);
    if (name.empty()) return false;
    const int mods = (k.mods.ctrl ? NX_KMOD_CTRL : 0) | (k.mods.alt ? NX_KMOD_ALT : 0);
    for (int i = 0, n = nx_core_keybind_count(); i < n; ++i) {
        nx_keybind kb;
        nx_core_keybind_get(i, &kb);
        if (kb.key && (kb.mods & ~NX_KMOD_SHIFT) == mods && !strcasecmp(kb.key, name.c_str())) return true;
    }
    return false;
}

bool Ui::keybinding(const maya::KeyEvent& k) {
    const int n = nx_core_keybind_count();
    if (n == 0) {
        // no file: the GUI's defaults, which the TUI's keys are, plus its
        // Check For Replace on space (Return is in submit())
        const auto* ck = std::get_if<maya::CharKey>(&k.key);
        if (ck && ck->codepoint == ' ' && k.mods.none()) check_replace();
        return false;
    }
    const std::string name = keyval_name(k);
    if (name.empty()) return false;
    const bool letter = name.size() == 1 && std::isalpha(static_cast<unsigned char>(name[0]));
    // shift is in a letter's case, and in the punctuation itself ("!" is
    // exclam, not <Shift>1); named keys carry it as a modifier
    const bool named = std::get_if<SpecialKey>(&k.key) != nullptr;
    const int mods = (k.mods.ctrl ? NX_KMOD_CTRL : 0) | (k.mods.alt ? NX_KMOD_ALT : 0)
                   | (k.mods.shift && named ? NX_KMOD_SHIFT : 0);
    for (int i = 0; i < n; ++i) {
        nx_keybind kb;
        nx_core_keybind_get(i, &kb);
        if (!kb.key) continue;
        int want = kb.mods;
        if (!named) want &= ~NX_KMOD_SHIFT;
        const bool same = letter ? std::strlen(kb.key) == 1 && std::tolower(kb.key[0]) == std::tolower(name[0])
                                 : name == kb.key || (name == "Return" && !strcmp(kb.key, "KP_Enter"));
        if (!same || want != mods) continue;
        const int r = run_binding(kb);
        if (r == 0) return true;
        // 1: it did its part and the key goes on (Check For Replace)
    }
    return false;
}

// fkeys.c's return values: 0 handled, 1 not (the key carries on)
int Ui::run_binding(const nx_keybind& kb) {
    Buffer* b = current();
    const std::string d1 = kb.d1 ? kb.d1 : "", d2 = kb.d2 ? kb.d2 : "";
    switch (kb.action) {
    case NX_KA_COMMAND:
        if (d1.empty()) return 1;
        nx_core_run_typed(core_key(cur), d1.c_str());
        return 0;
    case NX_KA_PAGE: {
        if (d1.empty()) return 1;
        if (!strcasecmp(d1.c_str(), "auto")) {
            const nx_key k = nx_core_lastact();
            if (!k || !buf(k)) return 1;
            switch_to(k);
            return 0;
        }
        char* end = nullptr;
        const long num = std::strtol(d1.c_str(), &end, 10);
        if (!end || *end) return 1;
        if (!d2.empty()) { step_buffer(static_cast<int>(num)); return 0; }   // relative
        auto o = ordered();
        if (num < 1 || static_cast<std::size_t>(num) > o.size()) return 1;
        switch_to(o[static_cast<std::size_t>(num - 1)]);
        return 0;
    }
    case NX_KA_INSERT: if (!d1.empty()) input.paste(d1); return 0;
    case NX_KA_SCROLL:
        if (!b) return 0;
        if (!strcasecmp(d1.c_str(), "Top")) b->view.to_top(b->chat);
        else if (!strcasecmp(d1.c_str(), "Bottom")) b->view.to_bottom();
        else if (!strcasecmp(d1.c_str(), "Up")) b->view.page_up(b->chat);
        else if (!strcasecmp(d1.c_str(), "Down")) b->view.page_down(b->chat);
        else if (d1 == "+1") b->view.scroll(b->chat, -1);
        else if (d1 == "-1") b->view.scroll(b->chat, 1);
        return 0;
    case NX_KA_SET_BUFFER: if (d1.empty()) return 1; input.set(d1); return 0;
    case NX_KA_HISTORY_UP: input.key(maya::KeyEvent{SpecialKey::Up, {}, ""}); return 0;
    case NX_KA_HISTORY_DOWN: input.key(maya::KeyEvent{SpecialKey::Down, {}, ""}); return 0;
    case NX_KA_COMPLETE: {
        const bool back = !strcasecmp(d1.c_str(), "Previous") || !strcasecmp(d1.c_str(), "Up");
        input.key(maya::KeyEvent{back ? SpecialKey::BackTab : SpecialKey::Tab, {}, ""});
        return 0;
    }
    case NX_KA_NICK_SELECT: users.move(!strcasecmp(d1.c_str(), "Up") ? -1 : 1); return 0;
    case NX_KA_REPLACE: check_replace(); return 1;
    case NX_KA_PUSH_HISTORY:
        if (!input.text().empty()) { input.commit_history(input.text()); input.clear(); }
        return 0;
    // moving tabs: the tree is in the core's order, it doesn't move
    default: return 1;
    }
}

void Ui::submit(bool sure) {
    Buffer* b = current();
    cmdpop.close();
    cmdpop.undismiss();
    if (nx_core_keybind_count() == 0) check_replace();   // the GUI's default Return binding
    std::string line = input.text();
    if (line.empty()) return;
    int lines = 0;
    for (std::size_t i = 0; i < line.size(); ++i) lines += line[i] != '\n' && (i == 0 || line[i - 1] == '\n');
    if (const int max = nx_core_pref_int("gui_input_paste_max"); !sure && max > 0 && lines > max && line[0] != nx_core_cmd_char()) {
        PendingDialog d{1, "Send", "Send these " + std::to_string(lines) + " lines to " + (b ? b->name : std::string("the server")) + "?"};
        d.on_yes = [this, to = cur] { if (cur == to) submit(true); };
        queue_dialog(std::move(d));
        return;
    }
    input.commit_history(line);
    input.clear();
    if (b) b->view.to_bottom();
    // a reply chosen: this line answers it (a /command goes on as one;
    // "//text" is text that starts with a slash)
    const char cc = nx_core_cmd_char();
    if (b && !b->reply_to.empty()
        && !(line[0] == cc && (line.size() < 2 || line[1] != cc))) {
        const std::string id = std::move(b->reply_to);
        b->reply_to.clear();
        nx_core_reply_send(core_key(cur), id.c_str(), line[0] == cc ? line.c_str() + 1 : line.c_str());
        return;
    }
    nx_core_input(core_key(cur), line.c_str());
    check_prefs();   // a /set shows at once
}

// A paste goes where a key would (key()'s order): never past an open
// window into the channel behind it.
void Ui::paste(const std::string& raw) {
    // a terminal without bracketed paste sends Enter's \r between the lines
    std::string s;
    s.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '\r') s += raw[i];
        else if (i + 1 == raw.size() || raw[i + 1] != '\n') s += '\n';
    }
    if (dialog.is_open()) { dialog.paste(s); return; }
    if (preview.open) return;
    if (netlist.is_open()) { netlist.paste(s); return; }
    if (prefs.is_open()) { prefs.paste(s); return; }
    if (chanlist.is_open()) { chanlist.paste(s); return; }
    if (people.is_open()) { people.paste(s); return; }
    if (transfers.is_open()) return;             // nothing to type in
    if (tools.is_open()) { tools.paste(s); return; }
    if (bouncer.is_open()) { bouncer.paste(s); return; }
    if (ctx.is_open() || menubar.is_open()) return;
    if (switcher.is_open()) {
        switcher_done(switcher.paste(s));
        return;
    }
    if (find_open) {
        find_line.paste(s);
        find_run(0);
        return;
    }
    // Several lines go in the input too (↵ between them), to look over: only
    // Enter sends, and asks first past gui_input_paste_max.
    while (!s.empty() && s.back() == '\n') s.pop_back();
    focus = Pane::Input;
    input.keep_newlines = true;
    input.paste(s);
    input.keep_newlines = false;
    refresh_cmdpopup();
}

}  // namespace nx::tui
