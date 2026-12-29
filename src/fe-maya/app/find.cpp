// SPDX-License-Identifier: MIT
// find.cpp: the find bar (Ctrl-F)

#include "ui.hpp"

namespace nx::tui {

ChatView::FindOpts Ui::find_opts() const {
    return {nx_core_pref_int("text_search_case_match") != 0, nx_core_pref_int("text_search_regexp") != 0,
            nx_core_pref_int("text_search_highlight_all") != 0};
}

void Ui::open_find() {
    if (!current()) return;
    find_open = true;
    find_line.set_prompt(Rich{"Find: ", role::title()});
    find_buf = cur;
    find_run(0);
}

void Ui::close_find() {
    find_open = false;
    for (auto& [k, bf] : bufs) bf->view.set_find({}, find_opts());
    find_line.clear();
    find_note.clear();
    find_bad = false;
}

// dir 0: the text changed (the newest match), -1 an older one, +1 newer
void Ui::find_run(int dir) {
    Buffer* b = current();
    if (!b) return;
    if (find_buf != cur) {                        // another tab: the old one forgets
        if (Buffer* o = buf(find_buf)) o->view.set_find({}, find_opts());
        find_buf = cur;
    }
    find_bad = false;
    if (!b->view.set_find(find_line.text(), find_opts())) {
        find_note = "Not a valid regular expression.";
        find_bad = true;
        return;
    }
    if (find_line.text().empty()) { find_note.clear(); return; }
    if (!b->view.find_step(b->chat, dir)) { find_note = "Nothing found."; find_bad = true; return; }
    const auto [at, n] = b->view.find_count(b->chat);
    find_note = std::to_string(at) + " of " + std::to_string(n);
}

void Ui::toggle_find_pref(const char* name) {
    nx_core_pref_set_int(name, nx_core_pref_int(name) ? 0 : 1);
    nx_core_prefs_save();               // as the GUI's checkboxes do
    find_run(0);
}

// true: the bar took it
bool Ui::find_key(const maya::KeyEvent& k) {
    using maya::SpecialKey;
    const auto* sk = std::get_if<SpecialKey>(&k.key);
    const auto* ck = std::get_if<maya::CharKey>(&k.key);
    if (sk) switch (*sk) {
        case SpecialKey::Escape: close_find(); return true;
        case SpecialKey::Enter: find_run(k.mods.shift ? +1 : -1); return true;
        case SpecialKey::Up: find_run(-1); return true;
        case SpecialKey::Down: find_run(+1); return true;
        case SpecialKey::Tab: case SpecialKey::BackTab: return true;
        case SpecialKey::PageUp: case SpecialKey::PageDown: return false;   // scroll the chat
        default: break;
    }
    if (ck && k.mods.alt && !k.mods.ctrl) {
        switch (ck->codepoint) {
        case 'c': toggle_find_pref("text_search_case_match"); return true;
        case 'r': toggle_find_pref("text_search_regexp"); return true;
        case 'a': toggle_find_pref("text_search_highlight_all"); return true;
        default: return false;
        }
    }
    if (ck && k.mods.ctrl) {
        if (ck->codepoint == 'f') return true;                 // already open
        if (ck->codepoint == 'g') { find_run(-1); return true; }  // as in a browser: the next one
        if (ck->codepoint != 'u' && ck->codepoint != 'w' && ck->codepoint != 'a' && ck->codepoint != 'e'
            && ck->codepoint != 'k' && ck->codepoint != 'h')
            return false;                                        // ^Q, ^S… stay global
    }
    const std::string before = find_line.text();
    const auto r = find_line.key(k);
    if (r == InputLine::Result::Unhandled) return false;
    if (find_line.text() != before) find_run(0);
    return true;
}

Rich Ui::find_bar(int w) const {
    const auto o = find_opts();
    auto opt = [](const char* label, bool on) {
        Rich r;
        r.append(on ? "[✓] " : "[ ] ", on ? role::title() : role::muted());
        r.append(label, role::muted());
        return r;
    };
    Rich right;
    if (!find_note.empty()) right.append(find_note + "  ", find_bad ? role::bad() : role::muted());
    right.append(Rich{"↑↓ ", role::muted()});
    right.append(opt("case ", o.match_case));
    right.append(opt("regex ", o.regex));
    right.append(opt("all ", o.all));
    right.append(Rich{"Esc", role::muted()});
    const int rw = display_width(right.text);
    Rich bar = find_line.row(std::max(10, w - rw - 1), true);
    bar.append(" ");
    bar.append(right);
    return bar.fit(w);
}

}  // namespace nx::tui
