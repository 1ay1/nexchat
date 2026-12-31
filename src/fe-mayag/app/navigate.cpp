// SPDX-License-Identifier: MIT
// navigate.cpp: moving between tabs, scrolling and searching

#include "app.hpp"

#include <locale>
#include <regex>

namespace nx::gui {

void reveal_current() {
    State& s = state();
    s.sync();
    // the tab strip: the current tab, and a bit of the next one
    if (const auto i = static_cast<std::size_t>(std::max(s.win.current, 0)); s.win.current >= 0 && i < s.win.tab_spans.size()) {
        ScrollState& ts = s.win.tab_scroll;
        const bool across = ts.axis == ScrollAxis::horizontal;
        float& off = across ? ts.offset.x : ts.offset.y;
        const float view = across ? ts.viewport.x : ts.viewport.y, peek = 24;
        const auto [from, to] = s.win.tab_spans[i];
        if (view > 0 && from - peek < off) off = std::max(from - peek, 0.0f);
        else if (view > 0 && to + peek > off + view) off = to + peek - view;
    }
    const auto vis = visible_tree_rows(s.win.chans);
    const auto it = std::ranges::find(vis, s.win.current);
    ScrollState& sc = s.win.tree_scroll;
    if (it == vis.end() || sc.viewport.y <= 0) return;
    const float h = std::round(look().list_font() * 1.25f) + (s.prefs.compact ? 3.0f : 7.0f), y = static_cast<float>(it - vis.begin()) * h;
    if (y < sc.offset.y) sc.offset.y = y;
    else if (y + h > sc.offset.y + sc.viewport.y) sc.offset.y = y + h - sc.viewport.y;
}

void show_row(int i) {
    State& s = state();
    if (i < 0 || i >= static_cast<int>(s.rows.size())) return;
    s.show(s.rows[static_cast<std::size_t>(i)], true);
    w().completion.reset();
    reveal_current();
}

void cycle(int dir) {
    const int n = static_cast<int>(state().rows.size());
    if (n > 0) show_row((std::max(state().win.current, 0) + dir + n) % n);
}

void scroll_chat(float dy) {
    State& s = state();
    ChatState& c = s.win.sess.chat;
    c.scroll.scroll_by({0, dy});
    if (c.scroll.at_bottom()) c.new_lines = 0;
    Buffer* b = s.front();
    if (dy > 0 && c.scroll.offset.y <= 0.5f && b != nullptr && !b->older_asked && !b->older_none && !b->stamps.empty()) {
        const int asked = nx_core_history_older(s.cur, b->stamps.front());
        b->older_asked = asked > 0;
        b->older_none = asked == 0;
        s.stale = true;
    }
}

void show_chat_line(int i) {
    ChatState& c = state().win.sess.chat;
    if (i >= 0 && i < static_cast<int>(c.lines.size())) c.show_line = i;
}

// ── Find ────────────────────────────────────────────────────────────────

namespace {
/// What the hits were looked for in: when none of it changed, they stand.
struct Looked {
    nx_key tab = 0;
    std::string query;
    bool match_case = false, regex = false;
    std::uint64_t lines_rev = 0;      // this tab's (ChatState::rev)
    bool operator==(const Looked&) const = default;
} looked;

/// One wchar_t for each character, counted as utf8_len() does.
std::wstring wide(std::string_view s) {
    std::wstring out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if ((c & 0xC0) == 0x80) continue;
        std::uint32_t cp = c < 0x80 ? c : c < 0xE0 ? c & 0x1Fu : c < 0xF0 ? c & 0x0Fu : c & 0x07u;
        for (std::size_t k = i + 1; k < s.size() && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80; ++k) cp = cp << 6 | (static_cast<unsigned char>(s[k]) & 0x3Fu);
        out += cp <= 0x10FFFF && (sizeof(wchar_t) > 2 || cp <= 0xFFFF) ? static_cast<wchar_t>(cp) : L'\uFFFD';
    }
    return out;
}

/// What's typed in Find; none while it's half a regular expression.
std::optional<std::wregex> pattern(const SearchState& f) {
    std::wstring text;
    for (const wchar_t c : wide(f.in.text)) {
        if (!f.regex && std::wstring_view{L"\\^$.|?*+()[]{}"}.contains(c)) text += L'\\';
        text += c;
    }
    static const std::locale letters = [] {      // the case of more than a-z
        for (const char* name : {"C.UTF-8", "en_US.UTF-8", ""})
            try { return std::locale{name}; } catch (const std::runtime_error&) {}
        return std::locale::classic();
    }();
    try {
        std::wregex re;
        re.imbue(letters);
        re.assign(text, f.match_case ? std::regex_constants::ECMAScript : std::regex_constants::ECMAScript | std::regex_constants::icase);
        return re;
    } catch (const std::regex_error&) {
        return std::nullopt;
    }
}
}  // namespace

void find_sync() {
    State& s = state();
    SessionView& v = s.win.sess;
    ChatState& c = v.chat;
    SearchState& f = v.search;
    v.input.focused = !(v.search_open && f.focused) && !s.win.go.open && !s.win.viewer.open;      // one caret
    if (!v.search_open) return;
    c.all_hits = f.highlight_all;
    Looked now{s.cur, f.in.text, f.match_case, f.regex, c.rev};
    if (now == looked) return;
    const bool same_question = now.tab == looked.tab && now.query == looked.query && now.match_case == looked.match_case && now.regex == looked.regex;
    // the current one stays the current one when only lines were added
    const ChatState::Hit was = c.hit >= 0 && c.hit < static_cast<int>(c.hits.size()) ? c.hits[static_cast<std::size_t>(c.hit)] : ChatState::Hit{};
    const int from_end = static_cast<int>(c.hits.size()) - c.hit;
    looked = std::move(now);
    c.hits.clear();
    c.hit = -1;
    if (!f.in.text.empty()) {
        const auto re = pattern(f);
        const auto each = [&](const std::string& in, auto&& hit) {
            const std::wstring text = wide(in);
            try {
                for (std::wsregex_iterator m{text.begin(), text.end(), *re}, end; m != end; ++m)
                    if (m->length() > 0) hit(static_cast<int>(m->position()), static_cast<int>(m->position() + m->length()));
            } catch (const std::regex_error&) {}      // too much work, on this line
        };
        if (re) {
            for (std::size_t i = 0; i < c.lines.size(); ++i) {
                if (c.lines[i].day) continue;
                const int line = static_cast<int>(i);
                const Split sp = split_tab(c.lines[i].text);
                const std::size_t before = c.hits.size();
                each(strip_irc(sp.right), [&](int a, int b) { c.hits.push_back({line, a, b}); });
                if (c.hits.size() == before && !c.lines[i].who.empty()) each(c.lines[i].who, [&](int, int) { if (c.hits.size() == before) c.hits.push_back({line, -1, -1}); });
            }
        }
    }
    const int n = static_cast<int>(c.hits.size());
    if (n > 0) {
        if (same_question && was.line >= 0) {
            for (int k = n - 1; k >= 0 && c.hit < 0; --k) if (c.hits[static_cast<std::size_t>(k)].line == was.line && c.hits[static_cast<std::size_t>(k)].from == was.from) c.hit = k;
            if (c.hit < 0) c.hit = std::clamp(n - from_end, 0, n - 1);
        } else {
            // the newest one that isn't below what's being read
            const float bottom = std::min(c.scroll.offset.y, c.scroll.max_offset.y) + c.scroll.viewport.y;
            c.hit = 0;
            for (int k = n - 1; k > 0; --k) {
                const auto l = static_cast<std::size_t>(c.hits[static_cast<std::size_t>(k)].line);
                if (l < c.tops.size() ? c.tops[l] < bottom : c.scroll.at_bottom()) { c.hit = k; break; }
            }
            show_chat_line(c.hits[static_cast<std::size_t>(c.hit)].line);
        }
    }
    f.found = n;
    f.at = c.hit;
}

void find(int dir) {
    SessionView& v = state().win.sess;
    if (!v.search_open) { ask_find(); if (v.search.in.text.empty()) return; find_sync(); return; }
    find_sync();
    ChatState& c = v.chat;
    const int n = static_cast<int>(c.hits.size());
    if (n == 0) return;
    c.hit = v.search.at = ((c.hit + dir) % n + n) % n;
    show_chat_line(c.hits[static_cast<std::size_t>(c.hit)].line);
}

/// The find bar: with what's selected in the chat, or what was last looked for.
void ask_find() {
    SessionView& v = state().win.sess;
    const auto [a, b] = v.chat.ordered();
    if (v.chat.has_selection() && v.chat.char_mode() && a.line == b.line) {
        v.search.in.text = selected_chat_text(v.chat);
        chat_select::clear(v.chat);
    }
    v.search_open = v.search.focused = true;
    v.search.in.caret_on = true;
    edit::select_all(v.search.in);
    looked = {};
}

void find_close() {
    SessionView& v = state().win.sess;
    v.search_open = v.search.focused = false;
    v.chat.hits.clear();
    v.chat.hit = -1;
}

/// Swap the front tab with its neighbour of the same network.
void App::move_tab(int dir) {
    State& s = state();
    const auto a = std::ranges::find(s.order, s.cur);
    if (a == s.order.end()) return;
    const Buffer& me = *s.bufs.at(s.cur);
    if (me.kind == ChanKind::server) return;
    for (auto b = a; dir < 0 ? b != s.order.begin() : b + 1 != s.order.end();) {
        b += dir;
        const Buffer& o = *s.bufs.at(*b);
        if (o.net == me.net && o.kind != ChanKind::server) { std::iter_swap(a, b); break; }
    }
    s.stale = true;
}

void App::move_family(int dir) {
    State& s = state();
    const Buffer* me = s.front();
    if (me == nullptr) return;
    std::vector<nx_key> nets;
    for (const nx_key k : s.order) if (std::ranges::find(nets, s.bufs.at(k)->net) == nets.end()) nets.push_back(s.bufs.at(k)->net);
    const auto at = std::ranges::find(nets, me->net) - nets.begin(), to = at + dir;
    if (to < 0 || to >= static_cast<std::ptrdiff_t>(nets.size())) return;
    std::swap(nets[static_cast<std::size_t>(at)], nets[static_cast<std::size_t>(to)]);
    std::vector<nx_key> order;
    for (const nx_key n : nets) for (const nx_key k : s.order) if (s.bufs.at(k)->net == n) order.push_back(k);
    s.order = std::move(order);
    s.stale = true;
}

}  // namespace nx::gui
