// SPDX-License-Identifier: MIT
// input.cpp: the input box, the other lines of text, and questions

#include "app.hpp"

namespace nx::gui {

/// The text an entry shows, or null when it isn't on screen.
std::string* entry_text(std::string_view id, std::size_t i) {
    Windows& x = w();
    if (id == "q" && !state().questions.empty()) return &state().questions.front().value;
    if (id == "nl-user") { std::string* f[] = {&x.nl.nick1, &x.nl.nick2, &x.nl.nick3, &x.nl.user}; return i < 4 ? f[i] : nullptr; }
    if (id == "nl-find") return &x.nl.filter;
    if (id == "nl-net-edit") return &x.nl.edit_text;
    if (id == "ne-entry") { std::string* f[] = {&x.ne.nick, &x.ne.nick2, &x.ne.real, &x.ne.user, &x.ne.password}; return i < 5 ? f[i] : nullptr; }
    if (id == "ne-list-edit") return &x.ne.edit_text;
    return tool_entry_text(id, i);
}

const std::vector<float>* entry_xs(std::string_view id, std::size_t i) {
    if (id == "nl-user") return &w().nl.xs[i];
    if (id == "nl-find") return &w().nl.xs[4];
    if (id == "nl-net-edit") return &w().nl.xs[5];
    if (id == "ne-entry") return &w().ne.xs[i];
    if (id == "ne-list-edit") return &w().ne.xs[5];
    return tool_entry_xs(id, i);
}

/// Show the caret where it is, in the view structs that draw it.
void entry_show() {
    Windows& x = w();
    const Entry& e = x.entry;
    x.nl.focus = e.id == "nl-user" ? static_cast<int>(e.i) : e.id == "nl-find" ? 4 : -1;
    x.ne.focus = e.id == "ne-entry" ? static_cast<int>(e.i) : -1;
    x.nl.caret = x.ne.caret = e.in.caret;
    x.nl.anchor = x.ne.anchor = e.in.sel_anchor;
    tool_entry_show();
}

void entry_commit() {
    Windows& x = w();
    tool_entry_commit();
    if (x.nl.edit_row >= 0) {
        const int i = netlist_picked();
        if (i >= 0 && !x.nl.edit_text.empty()) {
            nx_net n;
            nx_core_net_get(i, &n);
            nx_net m = n;
            m.name = x.nl.edit_text.data();
            nx_core_net_set(i, &m);
            nx_core_net_free(&n);
        }
        x.nl.edit_row = -1;
        netlist_fill();
    }
    if (x.ne.edit_row >= 0) {
        if (x.ne.edit_row < netedit_rows()) netedit_cell(x.ne.edit_row, x.ne.edit_col) = x.ne.edit_text;
        x.ne.edit_row = -1;
        netedit_store();
    }
}

void entry_focus(std::string_view id, std::size_t i, bool all) {
    std::string* t = entry_text(id, i);
    w().entry = {std::string{id}, i, {}};
    if (t != nullptr) w().entry.in.text = *t;
    if (all) edit::select_all(w().entry.in);
    entry_show();
}

void entry_changed() {
    Windows& x = w();
    if (std::string* t = entry_text(x.entry.id, x.entry.i)) *t = x.entry.in.text;
    if (x.entry.id == "nl-user") nx_core_user_set(x.nl.nick1.c_str(), x.nl.nick2.c_str(), x.nl.nick3.c_str(), x.nl.user.c_str());
    if (x.entry.id == "nl-find") netlist_fill();
    if (x.entry.id == "ne-entry") netedit_store();
    tool_entry_changed(x.entry.id, x.entry.i);
    entry_show();
}

void netedit_edit_cell(int row, int col) {
    entry_commit();
    if (row < 0 || row >= netedit_rows()) return;
    w().ne.selected = w().ne.edit_row = row;
    w().ne.edit_col = col;
    w().ne.edit_text = netedit_cell(row, col);
    entry_focus("ne-list-edit", 0, true);
}

void answer(bool ok) {
    State& s = state();
    if (s.questions.empty()) return;
    const Question q = std::move(s.questions.front());   // the answer may ask another
    s.questions.pop_front();
    w().entry = {};
    if (q.then) q.then(ok, q.value);
    else if (q.on_line) q.on_line(q.ud, ok, q.value.c_str());
    else if (q.on_yes) q.on_yes(q.ud, ok);
}

void ask_file(std::string title, std::string value, int flags, std::function<void(bool, const std::string&)> then) {
    struct Waiting { std::function<void(bool, const std::string&)> then; bool any = false; };
    auto wait = std::make_unique<Waiting>(then);
    const auto done = +[](void* ud, const char* path) {
        auto* x = static_cast<Waiting*>(ud);
        if (path != nullptr) { x->any = true; x->then(true, path); return; }
        const std::unique_ptr<Waiting> last{x};
        if (!last->any) last->then(false, {});
    };
    if (nx_ui_choose_file(title.c_str(), value.c_str(), flags, done, wait.get())) { (void)wait.release(); return; }
    // typed: a bare name would land wherever we were started from
    if (value.find('/') == std::string::npos) value.clear();
    ask(std::move(title), std::move(value), std::move(then));
}

/// Underline what's misspelled: words, not nicks, channels, links or commands.
void check_spelling() {
    InputState& in = state().win.sess.input;
    in.misspelled.clear();
    if (in.text.empty() || pref("gui_input_spell") == 0 || !w().spell->available()) return;
    std::vector<std::string> known = w().spell_ignored;
    for (const User& u : state().win.sess.users) known.push_back(u.nick);
    in.misspelled = nx::kit::spell::check_line(*w().spell, in.text, known, in.caret_at());
}

/// The "/" list offers values for an argument, not commands.
static bool cmd_args = false;

void after_edit() {
    State& s = state();
    SessionView& v = s.win.sess;
    check_spelling();
    CmdPopupState& cp = v.cmd;
    const int was = cp.selected;
    v.cmd_open = false;
    cp.items.clear();
    cp.hint.clear(); cp.hint_arg.clear(); cp.details.clear();
    w().cmd_inserts.clear();
    nx_cmd_list* l = nx_core_cmd_suggest(s.cur, v.input.text.c_str(), v.input.caret_at());
    if (l == nullptr) return;
    for (int i = 0; i < l->n; ++i) {
        const nx_cmd_item& c = l->items[i];
        cp.items.push_back({take(c.name), take(c.middle), take(c.desc), take(c.heading)});
        // a command goes in as it's shown, "/join"; a value for an argument as it is
        w().cmd_inserts.push_back(l->args ? take(c.insert) : take(c.name));
    }
    w().cmd_word = l->args ? l->word_start : 0;
    cmd_args = l->args != 0;
    cp.hint = take(l->usage);
    if (l->arg_start >= 0 && l->arg_end <= static_cast<int>(cp.hint.size()))
        cp.hint_arg = cp.hint.substr(static_cast<std::size_t>(l->arg_start), static_cast<std::size_t>(l->arg_end - l->arg_start));
    cp.details = take(l->desc);
    nx_cmd_list_free(l);
    cp.selected = std::clamp(was, 0, std::max(static_cast<int>(cp.items.size()) - 1, 0));
    v.cmd_open = !cp.items.empty() || !cp.hint.empty();
    w().cmd_picked = false;
}

bool cmd_enter_takes() {
    const State& s = state();
    const InputState& in = s.win.sess.input;
    const CmdPopupState& cp = s.win.sess.cmd;
    if (cp.selected < 0 || cp.selected >= static_cast<int>(w().cmd_inserts.size())) return false;
    if (w().cmd_picked) return true;
    // only the command itself, and only with nothing after it: "/join #a" is sent
    const int at = in.caret_at();
    if (cmd_args || at != static_cast<int>(in.text.size())) return false;
    const std::string typed = in.text.substr(0, static_cast<std::size_t>(at));
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
    };
    if (typed.size() < 2) return false;
    for (const std::string& known : w().cmd_inserts) if (same(known, typed)) return false;
    // what isn't ours is the server's, and goes to it as typed: "/who" isn't "/whois" cut short
    static constexpr std::string_view servers[] = {
        "who", "whowas", "lusers", "motd", "admin", "info", "links", "map", "stats", "time", "version", "oper", "kill",
        "wallops", "userhost", "userip", "ison", "knock", "rehash", "restart", "die", "squit", "connect", "trace", "users",
        "cap", "monitor", "watch", "silence", "accept", "help", "helpop", "ns", "cs", "ms", "os", "hs", "bs", "nickserv",
        "chanserv", "memoserv", "operserv", "hostserv", "botserv", "samode", "sajoin", "sapart", "kline", "gline", "zline",
        "dline", "unkline", "testline", "mkpasswd", "summon", "list", "names", "service", "servlist", "squery", "pass",
    };
    for (const std::string_view v : servers) if (same(v, std::string_view{typed}.substr(1))) return false;
    return true;
}

void cmd_insert(int i) {
    InputState& in = state().win.sess.input;
    if (i < 0 || i >= static_cast<int>(w().cmd_inserts.size())) return;
    const int at = in.caret_at(), from = std::min(w().cmd_word, at);
    const std::string with = w().cmd_inserts[static_cast<std::size_t>(i)] + " ";
    in.text.replace(static_cast<std::size_t>(from), static_cast<std::size_t>(at - from), with);
    edit::set_caret(in, from + static_cast<int>(with.size()));
    state().win.sess.cmd.selected = 0;
    after_edit();
}

void send_line(const std::string& line) {
    State& s = state();
    Buffer* b = s.front();
    if (b == nullptr || line.empty()) return;
    s.win.sess.chat.scroll.offset.y = 1.0e9f;
    s.win.sess.chat.new_lines = 0;
    if (!b->reply_to.empty() && line[0] != nx_core_cmd_char()) {
        const std::string id = std::exchange(b->reply_to, {});
        nx_core_reply_send(s.cur, id.c_str(), line.c_str());
    } else nx_core_input(s.cur, line.c_str());
}

void undo_note() {
    Windows& x = w();
    const State& s = state();
    const InputState& in = s.win.sess.input;
    if (x.undo_tab != s.cur) { x.undo_tab = s.cur; x.undo.clear(); x.redo.clear(); x.undo_now = {in.text, in.caret_at()}; return; }
    if (in.text == x.undo_now.first) { x.undo_now.second = in.caret_at(); return; }
    // typing goes back a stretch at a time, not letter by letter
    const auto now = std::chrono::steady_clock::now();
    const bool typing = in.text.size() > x.undo_now.first.size() && in.text.size() - x.undo_now.first.size() <= 4
                     && std::ranges::count(in.text, '\n') == std::ranges::count(x.undo_now.first, '\n');
    const bool goes_on = std::exchange(x.undo_typing, typing) && typing;
    if (!(goes_on && now - x.undo_at < 800ms && !x.undo.empty())) x.undo.push_back(x.undo_now);
    if (x.undo.size() > 200) x.undo.erase(x.undo.begin());
    x.undo_at = now;
    x.redo.clear();
    x.undo_now = {in.text, in.caret_at()};
}

void undo_step(bool back) {
    Windows& x = w();
    auto& from = back ? x.undo : x.redo;
    auto& to = back ? x.redo : x.undo;
    if (from.empty()) return;
    to.push_back(x.undo_now);
    x.undo_now = from.back();
    from.pop_back();
    InputState& in = state().win.sess.input;
    in.text = x.undo_now.first;
    in.sel_anchor = -1;
    edit::set_caret(in, x.undo_now.second);
    x.undo_typing = false;
    after_edit();
}

static void send_input() {
    InputState& in = state().win.sess.input;
    if (in.text.empty()) return;
    std::string line = in.text;
    if (char* r = nx_core_replace(line.c_str())) { line = r; nx_core_gfree(r); }
    w().history.push(line);
    edit::clear(in);
    in.misspelled.clear();
    state().win.sess.cmd_open = false;
    send_line(line);
}

void submit() {
    State& s = state();
    const std::string& text = s.win.sess.input.text;
    int lines = 0;
    for (std::size_t i = 0; i < text.size(); ++i) lines += text[i] != '\n' && (i == 0 || text[i - 1] == '\n');
    if (lines == 0) return;
    const int max = pref("gui_input_paste_max");
    if (max <= 0 || lines <= max) { send_input(); return; }
    const Buffer* b = s.front();
    s.questions.push_back({.kind = Question::yes_no, .text = "Send these " + std::to_string(lines) + " lines to " + (b ? b->name : "") + "?",
                           .then = [to = s.cur](bool ok, const std::string&) { if (ok && state().cur == to) send_input(); }});
}

void complete() {
    State& s = state();
    InputState& in = s.win.sess.input;
    std::vector<std::string> names;
    if (!w().completion.active()) {
        const int at = in.caret_at(), from = edit::prev_word(in.text, at);
        const std::string word = in.text.substr(static_cast<std::size_t>(from), static_cast<std::size_t>(at - from));
        static char out[65536];
        out[0] = out[1] = 0;
        nx_core_complete(s.cur, word.c_str(), from == 0, out, sizeof out);
        for (const char* p = out; *p; p += std::strlen(p) + 1) names.emplace_back(p);
    }
    edit::complete(in, w().completion, names, pref_str("completion_suffix") + " ");
}

/// A paste only ever goes in the box, its lines as lines: Return is what sends.
void paste(std::string_view text) {
    std::string s;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\r') s += text[i];
        else if (i + 1 == text.size() || text[i + 1] != '\n') s += '\n';
    }
    while (!s.empty() && s.back() == '\n') s.pop_back();
    if (s.empty()) return;
    edit::insert(state().win.sess.input, s);
    after_edit();
}

}  // namespace nx::gui
