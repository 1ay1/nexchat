// SPDX-License-Identifier: MIT
// cmdpop.cpp: the popup of commands over the input ("/...")

#include "ui.hpp"

namespace nx::tui {

std::string Ui::cmdpop_cmd() const {
    const std::string& t = input.text();
    if (t.empty() || t[0] != nx_core_cmd_char()) return {};
    const auto sp = t.find(' ');
    return t.substr(1, sp == std::string::npos ? std::string::npos : sp - 1);
}

void Ui::refresh_cmdpopup() {
    const std::string cmd = cmdpop_cmd();
    if (cmd.empty() && (input.text().empty() || input.text()[0] != nx_core_cmd_char())) {
        cmdpop.close();
        cmdpop.undismiss();
        return;
    }
    if (cmdpop.dismissed_for(cmd)) return;
    cmdpop.undismiss();
    nx_cmd_list* l = nx_core_cmd_suggest(core_key(cur), input.text().c_str(), static_cast<int>(input.cursor()));
    CmdPopup::Data d;
    if (l) {
        for (int i = 0; i < l->n; ++i) {
            const nx_cmd_item& it = l->items[i];
            d.items.push_back({it.name, it.middle, it.desc, it.insert, it.heading, it.cmd});
        }
        d.args = l->args != 0;
        d.word_start = l->word_start;
        d.usage = l->usage;
        d.arg_start = l->arg_start;
        d.arg_end = l->arg_end;
        d.desc = l->desc;
        d.example = l->example;
        nx_cmd_list_free(l);
    }
    cmdpop.set(std::move(d), input.text());
    moved_in_popup = false;
    cmdpop_details();
}

void Ui::cmdpop_details() {
    cmdpop.details.clear();
    if (const auto* s = cmdpop.selected(); s && !cmdpop.data().args && !s->cmd.empty())
        if (char* d = nx_core_cmd_details(s->cmd.c_str())) { cmdpop.details = d; nx_core_gfree(d); }
}

// put the selected item in the line (cmdpopup.c fill_in)
void Ui::cmdpop_fill() {
    const auto* it = cmdpop.selected();
    if (!it) return;
    const std::string text = input.text();
    const std::size_t cur = input.cursor();
    if (!cmdpop.data().args) {
        // the command: "/join " and what was after the name
        const auto sp = text.find(' ');
        std::string rest = sp == std::string::npos ? std::string() : text.substr(sp + 1);
        std::string ins = it->insert;
        for (char& c : ins) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::string t = std::string(1, nx_core_cmd_char()) + ins + " " + rest;
        input.set(t, ins.size() + 2);
    } else {
        const std::size_t ws = std::min<std::size_t>(static_cast<std::size_t>(cmdpop.data().word_start), text.size());
        const std::string before = text.substr(0, ws);
        const std::string after = text.substr(std::min(cur, text.size()));
        const bool space_after = !after.empty() && after[0] == ' ';
        std::string t = before + it->insert + (space_after ? "" : " ") + after;
        input.set(t, before.size() + it->insert.size() + 1);
    }
    refresh_cmdpopup();
}

// true: the popup took the key
bool Ui::cmdpop_key(const maya::KeyEvent& k) {
    if (!cmdpop.is_open()) return false;
    const auto* sk = std::get_if<SpecialKey>(&k.key);
    if (!sk) return false;
    switch (*sk) {
    case SpecialKey::Escape: cmdpop.dismiss(cmdpop_cmd()); return true;
    case SpecialKey::Up: if (!cmdpop.has_items()) return false; cmdpop.move(-1); moved_in_popup = true; cmdpop_details(); return true;
    case SpecialKey::Down: if (!cmdpop.has_items()) return false; cmdpop.move(+1); moved_in_popup = true; cmdpop_details(); return true;
    case SpecialKey::PageUp: if (!cmdpop.has_items()) return false; cmdpop.move(-8); moved_in_popup = true; cmdpop_details(); return true;
    case SpecialKey::PageDown: if (!cmdpop.has_items()) return false; cmdpop.move(+8); moved_in_popup = true; cmdpop_details(); return true;
    case SpecialKey::Tab:
        if (!cmdpop.has_items()) return false;
        cmdpop_fill();
        return true;
    case SpecialKey::Enter: {
        // the command list: Enter fills in the picked command, unless
        // what's typed is a whole command already (then it sends); values:
        // Enter fills in while a word is being picked, else sends
        if (cmdpop.has_items() && !cmdpop.data().args) {
            const std::string typed = cmdpop_cmd();
            const auto* s = cmdpop.selected();
            const bool whole = s && strcasecmp(s->insert.c_str(), typed.c_str()) == 0;
            bool any_whole = false;
            for (const auto& it : cmdpop.data().items) any_whole |= strcasecmp(it.insert.c_str(), typed.c_str()) == 0;
            if (!whole && !(any_whole && cmdpop.selected() == &cmdpop.data().items.front())) { cmdpop_fill(); return true; }
            cmdpop.close();
            return false;
        }
        if (cmdpop.has_items() && cmdpop.data().args) {
            const std::size_t ws = static_cast<std::size_t>(cmdpop.data().word_start);
            const std::string word = input.text().substr(std::min(ws, input.text().size()),
                                                         input.cursor() > ws ? input.cursor() - ws : 0);
            if (!word.empty() && moved_in_popup) { cmdpop_fill(); return true; }
        }
        cmdpop.close();
        return false;
    }
    default: return false;
    }
}

}  // namespace nx::tui
