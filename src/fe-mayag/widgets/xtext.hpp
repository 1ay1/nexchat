// SPDX-License-Identifier: MIT
#pragma once
// xtext.hpp — the chat box
//
// What it draws, in the text font (gui_text_font) on COL_BG:
//
//   12:31   alice│ the message, wrapped under itself
//                │ the next thing alice says: no name or time again
//   12:32       *│ bob joined (quiet: it isn't conversation)
//
//   * the left part ("alice", "*") is right-aligned to the indent, which
//     grows to fit the widest: margin + stamp + space + nick, capped at
//     text_max_indent (256), on a multiple of a space
//   * text_group: what the line above already says isn't said again. The
//     line under the pointer shows its own name and time
//   * a line that mentions you: a tint and an edge of COL_HILIGHT
//   * the marker line: COL_MARKER and "new", under the last line you had read
//   * selected text: COL_MARK_FG on COL_MARK_BG
//   * a link is in the accent, underlined while hovered, all its rows
//   * what Find found: a tint, the current one in the accent
//   * scrolled up: "↓ N new lines" at the bottom right (gui_jump_button);
//     unread lines above the view: "↑ N new" at the top right
//   * the line at the top of the view stays there, whatever happens to the
//     lines around it: a narrower window, history loaded, old lines dropped

#include "chat_text.hpp"
#include "controls.hpp"
#include "local_time.hpp"
#include <kit/irc/format.hpp>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace nx::kit::ui {

struct ChatLine {
    /// text: a line of its own with no left side (server text, a script's)
    enum Kind { message, action, notice, event, quote, text_only } kind = text_only;
    std::string stamp;        ///< already formatted ("12:31 ")
    std::string text;         ///< "left\tright", with mIRC codes
    std::string who;          ///< the nick on the left ("": none)
    std::time_t at = 0;
    bool day = false;         ///< a day separator: `text` is the date
    bool hilight = false;     ///< it mentions you
    bool mine = false;        ///< you said it
    bool sending = false;     ///< and the server doesn't have it yet
    /// where what people put on it ("👍 alice") starts in `text`; npos: nothing
    std::size_t react_at = std::string::npos;
    /// the line as it was said, without that
    [[nodiscard]] std::string_view said() const { return std::string_view{text}.substr(0, react_at); }

    /// its size, as last measured: thousands of lines are asked every frame
    struct Measured { float size = 0, width = -1, stamp = 0, left = 0; bool indent = true; int rows = 1; int bytes = -1; bool ascii = true, bytes_indent = true; };
    mutable Measured is{};
    /// as it was last drawn: which line it is among all there have been, and
    /// what in it can be clicked (LinkSink)
    mutable std::uint64_t serial = 0;
    mutable std::vector<std::string> links{};
};

/// The nick a line's left side is about: "alice", "@alice", "<alice>" and
/// "-alice-" are alice ("oscar bot", a bot's line, is oscar); "*" and "-->"
/// are nobody.
[[nodiscard]] inline std::string left_nick(std::string_view left) {
    const auto trim = [&](std::string_view of) {
        while (!left.empty() && of.find(left.front()) != std::string_view::npos) left.remove_prefix(1);
        while (!left.empty() && of.find(left.back()) != std::string_view::npos) left.remove_suffix(1);
    };
    trim(" <>");
    if (left.ends_with(" bot")) { left.remove_suffix(4); trim(" <>"); }
    if (left.size() > 2 && left.front() == '-' && left.back() == '-') { left.remove_prefix(1); left.remove_suffix(1); }
    if (left.size() > 1 && std::string_view{"~&@%+"}.find(left.front()) != std::string_view::npos) left.remove_prefix(1);
    const auto nick_char = [](unsigned char c) {
        return std::isalnum(c) != 0 || c >= 0x80 || std::string_view{"[]\\`_^{|}-"}.find(static_cast<char>(c)) != std::string_view::npos;
    };
    if (left.empty() || left.front() == '-' || !std::ranges::all_of(left, nick_char)) return {};
    return std::string{left};
}

/// The byte offset of codepoint `cp` in `s` (its size past the end).
[[nodiscard]] inline std::size_t cp_offset(std::string_view s, int cp) noexcept {
    std::size_t i = 0;
    for (int n = 0; i < s.size(); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) continue;
        if (n++ == cp) return i;
    }
    return s.size();
}
/// Codepoints [a, b) of `s`.
[[nodiscard]] inline std::string cp_substr(std::string_view s, int a, int b) {
    const std::size_t x = cp_offset(s, std::max(a, 0)), y = cp_offset(s, std::max(b, a));
    return std::string{s.substr(x, y - x)};
}

/// A place in the chat: a line, and a codepoint of its message text (-1:
/// the left of the line, where a selection takes whole lines).
struct ChatPos {
    int line = -1, col = -1;
    friend constexpr bool operator==(ChatPos, ChatPos) = default;
};

/// A link on the screen: the node it is, the line it's in, and what it goes to.
struct ChatLink { std::uint64_t node = 0; int line = -1; std::string what; };

namespace detail {

/// What a line shows of its left side, and the air above it.
struct RowShape { bool name = true, stamp = true; float gap = 0; };

/// The lines' shapes and heights, and what they were worked out for.
struct Laid {
    std::uint64_t rev = 0, look = 0;
    std::size_t count = 0;
    float cell = 0, width = 0, full = 0, stamp_w = 0;
    int marker = -1;
    bool plain = false;
    std::vector<RowShape> shapes;
    std::vector<float> heights;
};

}  // namespace detail

struct ChatState {
    std::vector<ChatLine> lines;
    /// a new number whenever `lines` changed. 0: nobody says, and nothing is
    /// kept from one frame to the next
    std::uint64_t rev = 0;
    int marker_after = -1;    ///< the marker line goes under this line
    int hover_line = -1;      ///< the line under the pointer
    int new_lines = 0;        ///< lines that came in while scrolled up
    bool plain = false;       ///< a server's tab: every line is an event, so none is quiet
    /// who's here, lowercase and sorted: a word in the chat that is one of
    /// them is that person (pointed at, it's underlined; clicked, it's theirs)
    std::vector<std::string> nicks{};
    std::uint64_t nicks_rev = 0;  ///< the same for them
    /// offset.y huge: stuck to the bottom. xtext() moves it when the lines
    /// above the view change height, so what's being read stays where it is
    mutable ScrollState scroll{};
    mutable int shifted = 0;      ///< lines put before the first one since the last frame (dropped: negative)
    mutable int show_line = -1;   ///< bring this line into view, once it's been laid out
    mutable bool unread = false;  ///< the marker line hasn't been on screen yet
    int ghosts = 0;               ///< lines at the end that are only here until the server sends them back
    int queued = 0;               ///< lines held back, for the server not to take it as flooding
    std::string sending{};        ///< said beside the last line on its way; empty: it isn't taking long
    bool can_reply = false;       ///< the line under the pointer can be answered: it has a Reply button
    /// what Find found, oldest first: codepoints [from, to) of a line's text
    /// (from -1: its nick), and which one is the current
    struct Hit { int line = -1, from = -1, to = -1; };
    std::vector<Hit> hits{};
    int hit = -1;
    bool all_hits = true;         ///< tint every one, not just the current
    /// a drag selection from the anchor to the end (-1: none). With the
    /// columns at -1 it takes whole lines [min, max]; else it runs from one
    /// character of the message text to another, as in a text view.
    int sel_anchor = -1, sel_end = -1;
    int sel_anchor_col = -1, sel_end_col = -1;
    /// where each line starts, in content px: written by xtext() as it
    /// lays the lines out, so a press can be mapped to a line
    mutable std::vector<float> tops{};
    /// the links on screen
    mutable std::vector<ChatLink> urls{};
    [[nodiscard]] const ChatLink* link_at(std::uint64_t node) const noexcept {
        const auto it = std::ranges::find(urls, node, &ChatLink::node);
        return it == urls.end() ? nullptr : &*it;
    }
    mutable detail::Laid laid{};
    /// how many lines there were before the first one: a line keeps its number
    /// when some above it go or come
    mutable std::int64_t before = 0;
    bool loading_older = false;   ///< asked the server for older messages
    /// where the box is in the window, and where its last line ends (content px)
    mutable Tracked place{.glue = true};
    mutable float bottom = 0;
    /// the message column, as xtext() last laid it out: where it starts,
    /// how wide it is, one cell and one row of the font
    mutable float text_x = 0, text_w = 0, cell_w = 8, line_h = 16;
    /// where each line's text starts below its top (the air above a speaker)
    mutable std::vector<float> body_dy{};

    [[nodiscard]] bool char_mode() const noexcept { return sel_anchor_col >= 0; }
    [[nodiscard]] bool has_selection() const noexcept {
        if (sel_anchor < 0 || sel_end < 0) return false;
        return !char_mode() || sel_anchor != sel_end || sel_anchor_col != sel_end_col;
    }
    /// the selection's ends, first one first
    [[nodiscard]] std::pair<ChatPos, ChatPos> ordered() const noexcept {
        ChatPos a{sel_anchor, sel_anchor_col}, b{sel_end, sel_end_col};
        if (b.line < a.line || (b.line == a.line && b.col < a.col)) std::swap(a, b);
        return {a, b};
    }
    [[nodiscard]] bool in_selection(int i) const noexcept {
        if (sel_anchor < 0 || sel_end < 0) return false;
        return i >= std::min(sel_anchor, sel_end) && i <= std::max(sel_anchor, sel_end);
    }
    /// The selected codepoints of line i's message text, in a character
    /// selection ({-1, -1}: none of it).
    [[nodiscard]] std::pair<int, int> selected_cols(int i) const noexcept {
        if (!char_mode() || !has_selection() || !in_selection(i)) return {-1, -1};
        const auto [a, b] = ordered();
        constexpr int all = 1 << 30;
        return {i == a.line ? a.col : 0, i == b.line ? b.col : all};
    }
    /// the line at content y (from tops)
    [[nodiscard]] int line_at(float y) const noexcept {
        if (tops.empty() || lines.empty()) return -1;
        const auto it = std::upper_bound(tops.begin(), tops.end(), y);
        const int i = static_cast<int>(it - tops.begin()) - 1;
        return std::clamp(i, 0, static_cast<int>(lines.size()) - 1);
    }
    /// The line at `p`, a point in the window (-1: none, or a day).
    [[nodiscard]] int line_under(Vec2 p) const noexcept {
        if (!place.ready() || !place.rect().contains(p)) return -1;
        const float y = p.y - place.rect().origin.y + std::clamp(scroll.offset.y, 0.0f, std::max(scroll.max_offset.y, 0.0f));
        const int i = y < bottom ? line_at(y) : -1;
        return i >= 0 && !lines[static_cast<std::size_t>(i)].day ? i : -1;
    }
    /// The place under (x, content y), from the last layout.
    [[nodiscard]] ChatPos pos_at(float x, float y) const {
        const int line = line_at(y);
        if (line < 0 || lines[static_cast<std::size_t>(line)].day) return {line, -1};
        if (x < text_x) return {line, -1};
        const TextRows rows = text_rows(strip_irc(split_tab(lines[static_cast<std::size_t>(line)].text).right), text_w);
        const float dy = static_cast<std::size_t>(line) < body_dy.size() ? body_dy[static_cast<std::size_t>(line)] : 0.0f;
        const int r = std::clamp(static_cast<int>((y - tops[static_cast<std::size_t>(line)] - dy) / std::max(line_h, 1.0f)), 0, rows.rows() - 1);
        return {line, rows.nearest(r, x - text_x)};
    }
    /// The word (or link) at a place: its codepoints [first, second).
    [[nodiscard]] std::pair<int, int> word_at(ChatPos p) const {
        if (p.line < 0 || p.col < 0) return {-1, -1};
        const std::string plain = strip_irc(split_tab(lines[static_cast<std::size_t>(p.line)].text).right);
        std::vector<std::size_t> at;   // byte offset of each codepoint
        for (std::size_t i = 0; i < plain.size(); ++i)
            if ((static_cast<unsigned char>(plain[i]) & 0xC0) != 0x80) at.push_back(i);
        const int n = static_cast<int>(at.size());
        const auto space = [&](int c) { return c < 0 || c >= n || plain[at[static_cast<std::size_t>(c)]] == ' '; };
        int a = std::min(p.col, n), b = a;
        if (space(a) && !space(a - 1)) a = b = a - 1;
        if (space(a)) return {p.col, p.col};
        while (!space(a - 1)) --a;
        while (!space(b)) ++b;
        // the word itself, not the comma after it or the brackets around it
        const auto sign = [&](int c) { return std::string_view{",.!?:;()<>\"'"}.find(plain[at[static_cast<std::size_t>(c)]]) != std::string_view::npos; };
        int x = a, y = b;
        while (y - 1 > x && sign(y - 1)) --y;
        while (x < y - 1 && sign(x)) ++x;
        return p.col >= x && p.col <= y ? std::pair{x, y} : std::pair{a, b};
    }
};

/// The selected text, as it would be pasted: a character selection copies
/// what's highlighted (later lines with their nick), a line selection whole
/// lines with their stamps.
[[nodiscard]] inline std::string selected_chat_text(const ChatState& ch) {
    if (!ch.has_selection()) return {};
    std::string out;
    const int a = std::min(ch.sel_anchor, ch.sel_end), b = std::max(ch.sel_anchor, ch.sel_end);
    for (int i = a; i <= b && i < static_cast<int>(ch.lines.size()); ++i) {
        const ChatLine& l = ch.lines[static_cast<std::size_t>(i)];
        const Split sp = split_tab(l.text);
        const std::string left = strip_irc(sp.left), right = strip_irc(sp.right);
        if (!ch.char_mode()) {
            out += l.stamp + left + (left.empty() ? "" : " ") + right + "\n";
            continue;
        }
        const auto [c0, c1] = ch.selected_cols(i);
        if (i > a) out += "\n" + (left.empty() ? std::string{} : left + " ");
        out += cp_substr(right, c0, c1);
    }
    return out;
}

/// Selecting in the chat with the pointer, as a text view does: a press on
/// the message text starts a character selection (a double press takes the
/// word, a triple the line), a press left of it -- on the stamp or nick --
/// takes whole lines. `x`, `y`: in the chat's content (scrolled) space.
namespace chat_select {
inline void press(ChatState& ch, float x, float y, int count) {
    const ChatPos p = ch.pos_at(x, y);
    ch.sel_anchor = p.line;
    ch.sel_end = -1;
    ch.sel_anchor_col = ch.sel_end_col = -1;
    if (p.line < 0) return;
    if (count >= 3 || (count == 2 && p.col < 0)) { ch.sel_end = p.line; return; }
    if (count == 2) {
        const auto [a, b] = ch.word_at(p);
        ch.sel_end = p.line;
        ch.sel_anchor_col = a;
        ch.sel_end_col = b;
        return;
    }
    ch.sel_anchor_col = p.col;   // -1 on the left: whole lines
}
inline void drag(ChatState& ch, float x, float y) {
    if (ch.sel_anchor < 0) return;
    const ChatPos p = ch.pos_at(x, y);
    ch.sel_end = p.line;
    if (ch.char_mode()) ch.sel_end_col = p.col < 0 ? 0 : p.col;
}
inline void clear(ChatState& ch) {
    ch.sel_anchor = ch.sel_end = -1;
    ch.sel_anchor_col = ch.sel_end_col = -1;
}
}  // namespace chat_select

inline constexpr float xtext_margin = 8.0f;        // the left margin
inline constexpr float xtext_top = 6.0f;           // above the first line, and under the last
inline constexpr float xtext_max_indent = 256.0f;  // text_max_indent

namespace detail {

[[nodiscard]] inline Rgb run_fg(const Look& L, const Run& r, Rgb dflt) {
    if (r.has_fg_rgb) return hex(r.fg_rgb);
    return r.fg >= 0 ? L.pal[r.fg] : dflt;
}
[[nodiscard]] constexpr bool is_url(std::string_view w) {
    return w.starts_with("http://") || w.starts_with("https://") || w.starts_with("www.") ||
           w.starts_with("irc://") || w.starts_with("ircs://");
}
/// A link as written in text, less the punctuation that ends a sentence.
[[nodiscard]] inline std::string url_of(std::string_view w) {
    while (!w.empty() && (w.back() == ' ' || w.back() == '.' || w.back() == ',' || w.back() == '!' || w.back() == '?'
                          || w.back() == ':' || w.back() == ';' || w.back() == '\'' || w.back() == '"' || w.back() == '>'
                          || (w.back() == ')' && w.find('(') == std::string_view::npos)))
        w.remove_suffix(1);
    return std::string{w};
}

/// one styled piece of text in the chat font
[[nodiscard]] inline Node chat_text(const Ui& u, std::string s, Rgb ink, std::optional<Rgb> back,
                                    const Run& r, bool link_hover) {
    auto t = text_owned(std::move(s)) | font(u.L.text_size) | monospace | fg(ink)
           | line_height(u.chat_line() / u.L.text_size) | no_ligatures;
    Node n = Node(std::move(t));
    auto& ts = n.style().text;
    if (r.bold) { ts.set |= text_bits::weight; ts.weight = FontWeight::bold; }
    if (r.italic) { ts.set |= text_bits::italic; ts.italic = true; }
    if (r.underline || link_hover) { ts.set |= text_bits::underline; ts.underline = true; }
    if (r.strike) { ts.set |= text_bits::strike; ts.strikethrough = true; }
    if (back) n.style().fill = solid_fill(*back);
    return n;
}

}  // namespace detail

/// Where the links of a line go: the k'th is the node id_of(id, first + k), and
/// `out` says what it is. A link that wraps is several nodes; they light up
/// together.
///
/// Not only addresses: a word that is someone's name is "\001name", a
/// channel's "\002#name" (link_nick, link_channel). Those are underlined
/// under the pointer and keep their colour.
struct LinkSink {
    std::string_view id;
    std::size_t first = 0;
    std::vector<std::string>* out = nullptr;
    std::string_view hot{};         ///< the address under the pointer, when it's in this line
    std::string_view whole{};       ///< all of the paragraph is this one (the name beside a message)
    const std::vector<std::string>* nicks = nullptr;    ///< words that are one of these (lowercase, sorted) are names
    bool channels = false;          ///< "#words" are channels
};
inline constexpr char link_nick = '\001', link_channel = '\002';
/// What a link of the chat is: an address (0), someone (link_nick), a channel (link_channel).
[[nodiscard]] inline char link_kind(std::string_view l) noexcept {
    return !l.empty() && (l[0] == link_nick || l[0] == link_channel) ? l[0] : '\0';
}

struct ParagraphOpts {
    bool selected = false;                      ///< the whole line is
    std::pair<int, int> sel{-1, -1};            ///< these codepoints are
    std::pair<int, int> lit{-1, -1};            ///< the current find
    float strength = 1;                         ///< under 1 the text steps back (its own colours less so)
    int limit = -1;                             ///< cut here, with an ellipsis
    LinkSink links{};
};

/// The text of a line, in the rows text_rows() gave it: a node for each piece
/// of a row that looks different from the one before.
[[nodiscard]] inline Node chat_paragraph(const Ui& u, std::string_view s, const TextRows& t, const ParagraphOpts& o = {}) {
    const Look& L = u.L;
    const Rgb dflt = o.selected ? L.pal.mark_fg() : L.pal.fg();
    // a link in the accent, where that reads on the chat's own background
    const bool accent_reads = mayag::contrast_ratio(L.ui.accent_ink, L.pal.bg().with_alpha(1.0f)) >= 3.0f;
    const int n = o.limit >= 0 ? std::min(o.limit, t.size()) : t.size();

    // the links, wherever the colours change inside them
    struct Link { int a, b; std::string url; };
    std::vector<Link> links;
    const bool names = o.links.nicks != nullptr && !o.links.nicks->empty();
    const bool urls = t.plain.find("://") != std::string::npos || t.plain.find("www.") != std::string::npos;
    if (o.links.out != nullptr && !o.links.whole.empty()) links.push_back({0, n, std::string{o.links.whole}});
    else if (o.links.out != nullptr && (urls || names || (o.links.channels && t.plain.find('#') != std::string::npos))) {
        const auto one_of = [&](int k, std::string_view set) { const auto c = t.text(k, k + 1); return c.size() == 1 && set.find(c[0]) != std::string_view::npos; };
        for (int i = 0; i < n;) {
            int j = i;
            while (j < n && t.text(j, j + 1) != " ") ++j;
            int a = i;
            while (a < j && one_of(a, "([{<\"'")) ++a;
            if (urls && a < j && detail::is_url(t.text(a, j))) {
                std::string url = detail::url_of(t.text(a, j));
                const int len = utf8_len(url);
                links.push_back({a, a + len, std::move(url)});
            } else if (names || o.links.channels) {
                // someone's name or a channel's, without what's around it: "@alice:", "(#chan)."
                int b = j;
                while (b > a && one_of(b - 1, ":,.!?;)>]}'\"")) --b;
                int na = a;
                while (na < b && one_of(na, "@+%~&")) ++na;
                const std::string_view chan = t.text(na, b), word = chan;
                if (o.links.channels && chan.size() > 1 && chan[0] == '#'
                    && !std::ranges::all_of(chan.substr(1), [](unsigned char c) { return std::isdigit(c) != 0; })      // "#123" is an issue
                    && chan.find_first_of(",\a") == std::string_view::npos) links.push_back({na, b, std::string(1, link_channel) + std::string{chan}});
                else if (names && !word.empty()) {
                    std::string low{word};
                    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (std::ranges::binary_search(*o.links.nicks, low)) links.push_back({na, b, std::string(1, link_nick) + std::string{word}});
                }
            }
            i = j + 1;
        }
    }

    std::vector<int> cuts{0, n};
    const auto cut = [&](int k) { if (k > 0 && k < n) cuts.push_back(k); };
    for (const int k : t.starts) cut(k);
    for (const Link& l : links) { cut(l.a); cut(l.b); }
    for (const auto& [a, b] : {o.sel, o.lit}) if (b > a) { cut(a); cut(b); }
    const std::vector<Run> runs = parse_irc(s);
    std::vector<int> ends;          // of the runs
    for (int at = 0; const Run& r : runs) { at += utf8_len(r.text); ends.push_back(at); cut(at); }
    std::ranges::sort(cuts);
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    const float lh = u.chat_line();
    std::vector<Node> rows, row;
    const auto end_row = [&] { rows.push_back((h_list(std::move(row)) | align(Align::start) | height(lh)).build()); row.clear(); };
    std::size_t run = 0, link = 0, next_row = 1;
    for (std::size_t c = 0; c + 1 < cuts.size(); ++c) {
        const int a = cuts[c], b = cuts[c + 1];
        if (next_row < t.starts.size() && a == t.starts[next_row]) { end_row(); ++next_row; }
        while (run < runs.size() && ends[run] <= a) ++run;
        while (link < links.size() && links[link].b <= a) ++link;
        if (run >= runs.size()) break;
        const Run& r = runs[run];
        const bool in_link = link < links.size() && a >= links[link].a;
        const auto inside = [&](std::pair<int, int> of) { return a >= of.first && b <= of.second && of.second > of.first; };
        Rgb ink = detail::run_fg(L, r, dflt);
        std::optional<Rgb> back;
        if (r.has_bg_rgb) back = hex(r.bg_rgb);
        else if (r.bg >= 0) back = L.pal[r.bg];
        if (r.reverse) { const Rgb f = ink; ink = back.value_or(L.pal.bg()); back = f; }
        if (o.selected || inside(o.sel)) { ink = L.pal.mark_fg(); back.reset(); }
        else if (inside(o.lit)) { ink = L.ui.selected_fg; back.reset(); }
        else if (in_link && link_kind(links[link].url) != link_nick && accent_reads && r.fg < 0 && !r.has_fg_rgb && !back) ink = L.ui.accent_ink;
        else if (o.strength < 1.0f) ink = ink.fade(r.fg >= 0 || r.has_fg_rgb ? std::min(o.strength + 0.2f, 1.0f) : o.strength);
        std::string piece{t.text(a, b)};
        // the spaces a row ends with hang over its edge: not drawn
        if (b < n && next_row < t.starts.size() && b == t.starts[next_row]) while (piece.size() > 1 && piece.back() == ' ') piece.pop_back();
        if (b == n && n < t.size()) piece += "\u2026";
        Node node_ = Node(node(detail::chat_text(u, std::move(piece), ink, back, r, in_link && links[link].url == o.links.hot)) | rigid);
        if (in_link && o.links.out != nullptr) {
            const std::size_t k = o.links.out->size();
            o.links.out->push_back(links[link].url);
            node_.style().id = node_id(o.links.id, o.links.first + k);
            node_.style().cursor = CursorShape::pointer;
        }
        row.push_back(std::move(node_));
    }
    if (row.empty()) row.push_back(Node(text<" "> | font(L.text_size) | monospace));
    end_row();
    return (v_list(std::move(rows)) | align(Align::start) | rigid).build();
}

inline constexpr int nick_cells = 18;       // a longer name is cut: it would take the room of everybody's text

/// The indent xtext settles on for these lines.
[[nodiscard]] inline float chat_indent(const Ui& u, const std::vector<ChatLine>& lines, float& stamp_w) {
    const float space = u.cell(), size = u.L.text_size + space;
    float left = 0;
    stamp_w = 0;
    for (const ChatLine& l : lines) {
        if (l.day) continue;
        if (l.is.size != size) {
            l.is = {.size = size, .stamp = u.advance(l.stamp, u.L.text_size, true), .left = text_rows(strip_irc(split_tab(l.text).left), 1.0e6f).width()};
        }
        if (u.L.prefs.stamp) stamp_w = std::max(stamp_w, l.is.stamp);
        left = std::max(left, l.is.left);
    }
    if (u.L.prefs.stamp) stamp_w += 2;   // the width of the stamp for now, plus 2
    float indent = xtext_margin + stamp_w + space + std::min(left, nick_cells * space);
    indent = std::min(indent, std::max(xtext_max_indent, xtext_margin + stamp_w + 10 * space));
    return std::ceil(indent / space) * space;
}

namespace detail {

/// The shape of every line. Grouped (text_group), someone who keeps talking
/// is named once, a time is given once, and there's a little air where the
/// speaker changes; a reply hangs under what it answers. Ungrouped, or with
/// the names run into the text (text_indent off): HexChat's plain rows.
[[nodiscard]] inline std::vector<RowShape> row_shapes(const Look& L, const ChatState& s, int marker_after) {
    std::vector<RowShape> out(s.lines.size());
    if (!L.prefs.group || !L.prefs.indent) return out;
    using K = ChatLine::Kind;
    constexpr std::time_t pause = 300;      // quiet for this long, a speaker is named again
    const float air = L.prefs.compact ? 1.0f : 7.0f;
    const auto aside = [](const ChatLine& l) { return l.kind == K::event || l.kind == K::text_only; };
    const ChatLine* prev = nullptr;
    std::string_view stamp;                 // the last one shown
    for (std::size_t i = 0; i < out.size(); ++i) {
        const ChatLine& l = s.lines[i];
        RowShape& r = out[i];
        if (marker_after >= 0 && static_cast<int>(i) == marker_after + 1) { prev = nullptr; stamp = {}; }
        if (l.day) { prev = nullptr; stamp = {}; continue; }
        const bool same = prev != nullptr && prev->kind == K::message && l.kind == K::message && !l.who.empty() && l.who == prev->who
                          && !l.hilight && l.at >= prev->at && l.at - prev->at < pause;
        const bool joined = same || (prev != nullptr && (prev->kind == K::quote || (aside(*prev) && aside(l))));
        r.name = !same;
        r.stamp = l.kind != K::quote && !same && l.stamp != stamp;
        // what one person says stays together, yet each message can be told from a wrapped line
        r.gap = prev == nullptr ? 0.0f : same ? (L.prefs.compact ? 0.0f : 2.0f) : joined ? 0.0f : air;
        if (r.stamp) stamp = l.stamp;
        prev = &l;
    }
    return out;
}

}  // namespace detail

/// The chat box. The scroll region is id_of(id); the jump button id_of(id, 1).
///
/// `s` must live in the model: the scroll node points at s.scroll. `width`
/// is the text area's width -- rows are measured before they are placed, so
/// a wrapped line has to know its width up front to get its height right
/// (0: a guess from the frame).
[[nodiscard]] inline Node xtext(const Ui& u, std::string_view id, const ChatState& s, float area_width = 0) {
    using K = ChatLine::Kind;
    const Look& L = u.L;
    u.c.track(s.place, node_id(id));
    const ChatFontFrame measuring{u};
    const float space = u.cell();
    const std::size_t count = s.lines.size();
    detail::Laid& laid = s.laid;
    const bool same_lines = s.rev != 0 && L.rev != 0 && laid.rev == s.rev && laid.look == L.rev && laid.count == count && laid.cell == space && laid.plain == s.plain;
    if (!same_lines) laid.full = chat_indent(u, s.lines, laid.stamp_w);
    const float full = laid.full, stamp_w = laid.stamp_w;
    const float indent = L.prefs.indent ? full : xtext_margin + stamp_w;
    const float lh = u.chat_line();
    const float area_w = (area_width > 0 ? area_width : u.c.size.x * 0.6f) - L.scrollbar_w();
    // the message column: what's right of the indent, less xtext's right margin
    const float right_w = std::max(area_w - indent - 8.0f, 40.0f);
    // remembered, so a press can be turned into a character
    s.text_x = L.prefs.indent ? indent : 1.0e9f;   // without the indent, selections take whole lines
    s.text_w = right_w;
    s.cell_w = space;
    s.line_h = lh;
    // without the indent the left part runs on into the message
    const auto body_of = [&](const ChatLine& l) {
        const Split sp = split_tab(l.text);
        return L.prefs.indent || sp.left.empty() ? std::string{sp.right} : std::string{sp.left} + "\x0f " + std::string{sp.right};
    };

    // Every line's height is known before anything is built, so only the lines
    // near the viewport become nodes. One that isn't near is guessed at from
    // its length (the font is monospace), and wrapped when it's come to:
    // pulling the window's edge wraps a screenful, not the whole scrollback.
    const auto lay = [&](const ChatLine& l) {
        l.is.width = right_w;
        l.is.indent = L.prefs.indent;
        l.is.rows = text_rows(strip_irc(body_of(l)), right_w).rows();
    };
    const auto known = [&](const ChatLine& l) { return l.day || (l.is.width == right_w && l.is.indent == L.prefs.indent); };
    const auto guess = [&](const ChatLine& l) {
        // (how long it is doesn't change with the width: it's looked at once)
        if (l.is.bytes < 0 || l.is.bytes_indent != L.prefs.indent) {
            const std::string text = strip_irc(body_of(l));
            l.is.bytes = static_cast<int>(text.size());
            l.is.ascii = std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
            l.is.bytes_indent = L.prefs.indent;
        }
        const float wide = static_cast<float>(l.is.bytes) * space;
        l.is.rows = std::max(1, static_cast<int>(std::ceil(wide / right_w)));
        // it fits, and every byte is a cell: that's no guess
        if (wide <= right_w && l.is.ascii) { l.is.width = right_w; l.is.indent = L.prefs.indent; }
    };
    // the line at the top of the view now, and how far into it
    const bool stuck = s.scroll.offset.y >= s.scroll.max_offset.y - 0.5f && s.scroll.max_offset.y > 0;
    int reading = -1;
    float into = 0;
    if (s.scroll.offset.y < s.scroll.max_offset.y - 0.5f && !s.tops.empty()) {
        const auto it = std::upper_bound(s.tops.begin(), s.tops.end(), s.scroll.offset.y);
        if (it != s.tops.begin()) {
            reading = static_cast<int>(it - s.tops.begin()) - 1;
            into = s.scroll.offset.y - s.tops[static_cast<std::size_t>(reading)];
            reading += s.shifted;
            if (reading < 0) reading = 0, into = 0;
        }
    }
    s.before -= std::exchange(s.shifted, 0);
    // the marker line says where the new starts, so with nothing new there's none
    const int marker = L.prefs.show_marker && s.marker_after >= 0 && s.marker_after + 1 < static_cast<int>(count) ? s.marker_after : -1;
    const float marker_h = std::round(L.ui_size * 1.25f);
    const std::vector<detail::RowShape>& shapes = laid.shapes;
    std::vector<float>& heights = laid.heights;
    const auto height_of = [&](std::size_t i) {
        const ChatLine& l = s.lines[i];
        return (l.day ? lh + (L.prefs.compact ? 4.0f : 12.0f) : shapes[i].gap + lh * static_cast<float>(l.is.rows)) + (static_cast<int>(i) == marker ? marker_h : 0.0f);
    };
    float total = s.bottom + xtext_top;
    const auto add_up = [&] {
        total = xtext_top;
        for (std::size_t i = 0; i < count; ++i) { s.tops[i] = total; total += heights[i]; }
        s.bottom = total;
        total += xtext_top;
    };
    if (!same_lines || laid.width != right_w || laid.marker != marker) {
        laid.shapes = detail::row_shapes(L, s, marker);
        heights.resize(count);
        s.tops.resize(count);
        s.body_dy.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            if (!known(s.lines[i])) guess(s.lines[i]);
            s.body_dy[i] = shapes[i].gap;
            heights[i] = height_of(i);
        }
        laid.rev = s.rev, laid.look = L.rev, laid.count = count, laid.cell = space, laid.plain = s.plain, laid.width = right_w, laid.marker = marker;
        add_up();
    }
    const float view_h = s.scroll.viewport.y > 0 ? s.scroll.viewport.y : std::max(u.c.size.y, 600.0f);
    int show = std::exchange(s.show_line, -1);
    float end = 0, view_top = 0;
    std::size_t first = 0, last = 0;       // [first, last) are built
    for (int again = 0; again < 8; ++again) {
        end = std::max(total - view_h, 0.0f);
        if (reading >= 0 && reading < static_cast<int>(count)) {
            const auto r = static_cast<std::size_t>(reading);
            s.scroll.offset.y = std::clamp(s.tops[r] + std::min(into, heights[r]), 0.0f, end);
        } else if (stuck) s.scroll.offset.y = 1.0e9f;
        if (show >= 0 && show < static_cast<int>(count)) {
            // where it is, when it's already in view; else a third of the way down
            const auto k = static_cast<std::size_t>(show);
            const float now = std::min(s.scroll.offset.y, end);
            if (s.tops[k] < now || s.tops[k] + heights[k] > now + view_h) s.scroll.offset.y = std::clamp(s.tops[k] - view_h / 3, 0.0f, end);
            // and there it stays, whatever the lines around it turn out to be
            reading = show;
            into = std::min(s.scroll.offset.y, end) - s.tops[k];
            show = -1;
        }
        view_top = std::clamp(s.scroll.offset.y, 0.0f, end);
        const float lo = view_top - view_h / 2, hi = view_top + view_h * 1.5f;
        first = static_cast<std::size_t>(std::max<std::ptrdiff_t>(std::upper_bound(s.tops.begin(), s.tops.end(), lo) - s.tops.begin() - 1, 0));
        last = static_cast<std::size_t>(std::upper_bound(s.tops.begin(), s.tops.end(), hi) - s.tops.begin());
        bool moved = false;
        for (std::size_t i = first; i < last; ++i) {
            if (known(s.lines[i])) continue;
            lay(s.lines[i]);
            if (const float h = height_of(i); h != heights[i]) heights[i] = h, moved = true;
        }
        if (!moved) break;
        add_up();
    }
    foresee(s.scroll, total);
    const float marker_y = marker >= 0 ? s.tops[static_cast<std::size_t>(marker)] + heights[static_cast<std::size_t>(marker)] : 0.0f;
    // seen, once it's known what's in view: a tab's first frame only guesses its height
    if (marker < 0 || (s.scroll.viewport.y > 0 && marker_y > view_top)) s.unread = false;

    const std::string url_id = std::string{id} + "-url";
    ChatLink hot;                   // the link under the pointer
    for (const ChatLink& k : s.urls) if (u.hovered(k.node)) hot = k;
    s.urls.clear();
    static std::uint64_t serials = 0;
    // Find's, by line
    const auto hits_of = [&](int line) {
        return std::ranges::equal_range(s.hits, line, {}, &ChatState::Hit::line);
    };
    const Rgb ink = L.pal.fg(), alert = L.pal[COL_HILIGHT];
    const float small = std::round(L.ui_size * 0.85f);
    const bool selecting = u.c.pressed(node_id(id));
    // A line has the same seat for as long as it's near the view, so one that
    // only moved is the one that was drawn before (as seated_rows, which knows
    // how high its rows are)
    std::vector<Node> rows(std::bit_ceil(std::max(last - first, static_cast<std::size_t>(2 * view_h / lh) + 4)) + 1);
    const auto put = [&](std::size_t seat, float y, float h_, Node n) { rows[seat] = (node(std::move(n)) | size(pct(100), px(h_)) | absolute(0, y)).build(); };
    for (std::size_t i = first; i < last; ++i) {
        const std::size_t seat = static_cast<std::size_t>(s.before + static_cast<std::int64_t>(i) + (std::int64_t{1} << 40)) % (rows.size() - 1);
        const ChatLine& l = s.lines[i];
        const detail::RowShape& shape = shapes[i];
        const int at = static_cast<int>(i);
        const float row_h = heights[i] - shape.gap - (at == marker ? marker_h : 0.0f);
        if (l.day) {
            const auto rule = [&] { return box() | height(1) | grow() | bg(paint::veil(L.pal.bg(), ink, 0.14f)); };
            put(seat, s.tops[i], row_h, u.memo(MemoKey{}.add(l.text).add(row_h), [&] {
                return (h(rule(), text_owned(l.text) | font(small) | bold | fg(ink.fade(L.faint(0.6f))), rule())
                        | gap(10) | align(Align::center) | pad(0, 12) | height(row_h) | fill_width()).build();
            }));
        } else {
            const bool selected = !s.char_mode() && s.in_selection(at);
            const bool over = at == s.hover_line && !selecting;
            // housekeeping steps back from the conversation
            const float strength = l.sending ? 0.5f : l.kind == K::event && !s.plain ? L.faint(0.66f) : 1.0f;
            const auto found_here = hits_of(at);
            const auto sel = s.selected_cols(at);
            const bool waits = l.sending && !s.sending.empty() && (at + 1 == static_cast<int>(count) || !s.lines[static_cast<std::size_t>(at) + 1].sending);
            const std::string_view lit_link = hot.line == at ? std::string_view{hot.what} : std::string_view{};
            const auto draw = [&]() -> Node {
            l.links.clear();
            std::vector<Node> cells;
            // a mention's edge
            if (l.hilight && !selected) { cells.push_back((box() | size(3, row_h) | bg(alert)).build()); cells.push_back(gap_box(xtext_margin - 3, 1)); }
            else cells.push_back(gap_box(xtext_margin, 1));
            if (L.prefs.stamp) {
                const bool shown = shape.stamp || over || selected;
                cells.push_back((text_owned(shown ? l.stamp : std::string{" "}) | font(L.text_size) | monospace | line_height(lh / L.text_size)
                                 | fg(selected ? L.pal.mark_fg() : ink.fade(L.faint(0.55f))) | width(stamp_w) | height(lh)).build());
            }
            if (L.prefs.indent) {
                // the left part: right-aligned to the indent
                const bool shown = shape.name || over || selected;
                const std::string name{shown ? split_tab(l.text).left : std::string_view{}};
                const TextRows lt = text_rows(strip_irc(name), 1.0e6f);
                const float room = std::max(indent - xtext_margin - stamp_w - space, 0.0f);
                int limit = -1;
                if (lt.width() > room + 0.5f) for (limit = lt.size(); limit > 0 && lt.at(limit) + space > room + 0.5f;) --limit;
                // the name is theirs to point at and click
                const std::string theirs = l.who.empty() || name.empty() ? std::string{} : std::string(1, link_nick) + l.who;
                Node left = chat_paragraph(u, name, lt, {.selected = selected, .strength = shape.name ? strength : L.faint(0.55f), .limit = limit,
                                                         .links = theirs.empty() ? LinkSink{}
                                                                                 : LinkSink{url_id, l.serial * 256, &l.links, lit_link, theirs}});
                cells.push_back((h(spacer(), node(std::move(left))) | width(room) | rigid).build());
                cells.push_back(gap_box(space, 1));
            }
            const std::string body = body_of(l);
            const TextRows rt = text_rows(strip_irc(body), right_w);
            // rectangles under the text: whole characters, row by row
            std::vector<Node> layer;
            const auto under = [&](int from, int to, Rgb c, float round_) {
                for (int r = 0; r < rt.rows(); ++r) {
                    const int rs = rt.starts[static_cast<std::size_t>(r)], a = std::max(from, rs), b = std::min(std::min(to, rt.size()), rt.row_end(r));
                    if (b <= a) continue;
                    const float x0 = rt.at(a) - rt.at(rs), x1 = std::min(rt.at(b) - rt.at(rs), right_w + 8);
                    layer.push_back((box() | size(x1 - x0, lh) | radius(round_) | bg(c) | absolute(x0, static_cast<float>(r) * lh)).build());
                }
            };
            std::pair<int, int> lit{-1, -1};
            bool found = false;         // in its nick
            // Find counts from the message; without the indent the name is in front of it
            const Split sides = split_tab(l.text);
            const int before = L.prefs.indent || sides.left.empty() ? 0 : utf8_len(strip_irc(sides.left)) + 1;
            for (const ChatState::Hit& h : found_here) {
                const bool current = &h - s.hits.data() == s.hit;
                if (!current && !s.all_hits) continue;
                if (h.from < 0) { found = true; continue; }
                if (current) lit = {before + h.from, before + h.to};
                under(before + h.from, before + h.to, current ? L.ui.selected_bg : L.ui.selected_bg.with_alpha(1.0f).fade(0.3f), 2);
            }
            if (sel.first >= 0 && sel.second > sel.first) under(sel.first, sel.second, L.pal.mark_bg(), 0);
            Node right = chat_paragraph(u, body, rt, {.selected = selected, .sel = sel, .lit = lit, .strength = strength,
                                                      .links = {url_id, l.serial * 256, &l.links, lit_link, {}, &s.nicks, true}});
            layer.push_back(std::move(right));
            right = (z(std::move(layer)) | width(right_w) | rigid).build();
            cells.push_back(std::move(right));
            Node row = (h_list(std::move(cells)) | align(Align::start) | fill_width() | min_size(0, row_h)).build();
            if (selected) row = (node(std::move(row)) | bg(L.pal.mark_bg())).build();
            else if (l.hilight)
                row = (node(std::move(row)) | bg(paint::veil(L.pal.bg(), alert, (L.dark ? 0.16f : 0.14f) + (over ? 0.05f : 0.0f)))).build();
            else if (found) row = (node(std::move(row)) | bg(paint::veil(L.pal.bg(), L.ui.selected_bg, 0.2f))).build();
            else if (over) row = (node(std::move(row)) | bg(paint::veil(L.pal.bg(), ink, 0.045f))).build();
            if (waits) {
                // the last line on its way says so, and stops the rest
                std::vector<Node> bits;
                bits.push_back(spacer().build());
                bits.push_back((h(text_owned(s.sending) | font(small) | fg(ink.fade(0.75f))) | pad(0, 6) | height(lh) | align(Align::center) | bg(L.pal.bg().with_alpha(1.0f))).build());
                if (s.queued > 0) {
                    const bool on = u.hov(id, 4);
                    const Rgb face = mix(L.pal.bg().with_alpha(1.0f), on ? L.ui.selected_bg.with_alpha(1.0f) : ink, on ? 1.0f : 0.12f);
                    Node stop = (h(text<"Stop"> | font(small) | fg(on ? L.ui.selected_fg : ink.fade(0.85f))) | pad(0, 8) | height(lh) | align(Align::center)
                                 | radius(L.r(L.skin->radius)) | bg(face)).build();
                    stop.style().id = node_id(id, 4);
                    stop.style().cursor = CursorShape::pointer;
                    bits.push_back(std::move(stop));
                }
                bits.push_back(gap_box(6, 1));
                row = (z(node(std::move(row)), h_list(std::move(bits)) | align(Align::center) | size(pct(100), px(lh)) | absolute(0, row_h - lh)) | fill_width()).build();
            }
            else if (over && s.can_reply && !selected) {
                // what can be done with it, where the pointer already is
                const bool on = u.hov(id, 3);
                const Rgb face = mix(L.pal.bg().with_alpha(1.0f), on ? L.ui.selected_bg.with_alpha(1.0f) : ink, on ? 1.0f : 0.12f);
                Node reply = (h(text<"Reply"> | font(small) | fg(on ? L.ui.selected_fg : ink.fade(0.85f))) | pad(0, 8) | height(lh) | align(Align::center)
                              | radius(L.r(L.skin->radius)) | bg(face)).build();
                reply.style().id = node_id(id, 3);
                reply.style().cursor = CursorShape::pointer;
                row = (z(node(std::move(row)), h(spacer(), node(std::move(reply)), gap_box(6, 1)) | size(pct(100), px(lh)) | absolute(0, 0)) | fill_width()).build();
            }
            return row;
            };
            // drawn before as it is now? (a line nobody numbered is a new one,
            // whatever it says: its links are to be found)
            if (l.serial == 0) l.serial = ++serials;
            MemoKey key;
            key.add(l.serial).add(l.text).add(l.stamp).add(l.who).add(static_cast<int>(l.kind)).add(l.hilight).add(strength)
                .add(shape.name).add(shape.stamp).add(selected).add(over).add(over && s.can_reply).add(sel.first).add(sel.second)
                .add(right_w).add(indent).add(stamp_w).add(row_h).add(space).add(s.nicks_rev).add(lit_link).add(s.all_hits);
            for (const ChatState::Hit& h : found_here) key.add(h.from).add(h.to).add(&h - s.hits.data() == s.hit);
            put(seat, s.tops[i] + shape.gap, row_h, waits || s.rev == 0 ? draw() : u.memo(key, draw));
            for (std::size_t k = 0; k < l.links.size(); ++k) s.urls.push_back({node_id(url_id, l.serial * 256 + k), at, l.links[k]});
        }
        if (at == marker) {
            const Rgb mk = L.pal[COL_MARKER];
            put(rows.size() - 1, marker_y - marker_h, marker_h, (h(box() | height(1) | grow() | bg(mk), text<"new"> | font(small) | bold | fg(mk))
                            | gap(8) | align(Align::center) | pad(0, 10, 0, xtext_margin) | height(marker_h) | fill_width()).build());
        }
    }

    Node text_area = (v(z(std::move(rows)) | height(total) | fill_width() | rigid) | scroll(s.scroll) | fill_both() | clip).build();
    text_area.style().id = node_id(id);
    text_area.style().cursor = CursorShape::text;   // it's text you can select; links show the hand

    std::vector<Node> layers;
    layers.push_back(std::move(text_area));
    // the separator, the whole height of the box
    if (L.prefs.indent && L.prefs.show_sep) {
        const float x = indent - std::floor((space + 1) / 2);
        if (L.modern() && L.glow() > 0.0f)   // a glowing theme: a hairline in its accent
            layers.push_back((box() | size(px(1), pct(100)) | bg(L.ui.selected_bg.fade(L.dark ? 0.16f : 0.12f)) | absolute(x, 0)).build());
        else if (L.modern())
            layers.push_back((box() | size(px(1), pct(100)) | bg(paint::hair(L, 0.1f)) | absolute(x, 0)).build());
        else if (L.prefs.thin_sep)
            layers.push_back((box() | size(px(1), pct(100)) | bg(paint::veil(L.pal.bg(), L.pal.fg(), 0.18f)) | absolute(x, 0)).build());
        else
            layers.push_back((h(box() | width(1) | fill_height() | bg(hex(0x111111)),
                                box() | width(1) | fill_height() | bg(hex(0xffffff)))
                              | size(px(2), pct(100)) | absolute(x - 1, 0)).build());
    }
    if (L.overlay_scrollbars) layers.push_back(vscroll_indicator(u, s.scroll, L.pal.fg()));
    if (s.loading_older)
        layers.push_back((v(h(spacer(), h(text<"Loading earlier messages\u2026"> | font(small) | fg(ink.fade(0.8f))) | pad(4, 12)
                                            | radius(L.r(L.skin->radius + 1)) | bg(mix(L.pal.bg().with_alpha(1.0f), ink, 0.08f)) | border(1, ink.fade(0.2f)), spacer()))
                          | pad(8) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    // over the chat, so solid: news lights them in the accent
    const auto pill = [&](std::size_t part, std::string what, bool news, bool top) {
        const bool hov = u.hov(id, part), lit = hov || news;
        const Rgb face = lit ? (hov ? lighten(L.ui.selected_bg, 0.04f) : L.ui.selected_bg) : mix(L.pal.bg().with_alpha(1.0f), L.pal.fg(), 0.08f);
        Node p = (h(text_owned(std::move(what)) | font(L.ui_size) | fg(lit ? L.ui.selected_fg : L.pal.fg()))
                  | pad(4, 10) | radius(L.r(L.skin->radius + 1)) | bg(face) | border(1, lit ? darken(L.ui.selected_bg, 0.08f) : L.pal.fg().fade(0.22f))
                  | shadow(8, colors::black.fade(L.dark ? 0.45f : 0.18f), {0, 2})).build();
        p.style().id = node_id(id, part);
        p.style().cursor = CursorShape::pointer;
        std::vector<Node> col;
        if (!top) col.push_back(spacer().build());
        col.push_back((h(spacer(), node(std::move(p)))).build());
        layers.push_back((v_list(std::move(col)) | pad(8) | size(pct(100), pct(100)) | absolute(0, 0)).build());
    };
    // "↓ N new lines": only while scrolled up
    if (L.prefs.jump_button && s.scroll.scrollable_y() && !s.scroll.at_bottom())
        pill(1, s.new_lines > 0 ? "\u2193 " + std::to_string(s.new_lines) + (s.new_lines == 1 ? " new line" : " new lines")
                                : std::string{"\u2193 Jump to latest"}, s.new_lines > 0, false);
    // "↑ N new since 14:02": what came while you were away begins above
    if (L.prefs.jump_button && s.unread && marker >= 0) {
        int fresh = 0;
        std::time_t since = 0;
        for (std::size_t i = static_cast<std::size_t>(marker) + 1; i < count; ++i) {
            const ChatLine& l = s.lines[i];
            if (l.day || l.kind == K::event || l.kind == K::quote) continue;
            if (fresh++ == 0) since = l.at;
        }
        if (fresh > 0) {
            const std::tm tm = nx::local_time(since);
            char at[16] = "";
            (void)std::strftime(at, sizeof at, "%H:%M", &tm);
            pill(2, "\u2191 " + std::to_string(fresh) + " new since " + at, true, true);
        }
    }
    Node area = (z(std::move(layers)) | grow(1, 1) | min_size(0, 0) | fill_height()).build();
    if (L.modern())
        return (h(node(std::move(area)) | pad(0, 0, 0, 4), node(vscrollbar(u, s.scroll, L.pal.fg(), L.pal.bg(), std::string{id} + "-sb")))
                | fill_both() | bg(L.pal.bg())).build();
    if (L.overlay_scrollbars) return frame(u, (node(std::move(area)) | fill_both() | bg(L.pal.bg())).build());
    return frame(u, (h(node(std::move(area)), node(vscrollbar(u, s.scroll, L.ui.fg, L.ui.bg, std::string{id} + "-sb")))
                     | fill_both() | bg(L.pal.bg())).build());
}

}  // namespace nx::kit::ui
