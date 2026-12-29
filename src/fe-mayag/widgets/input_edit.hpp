// SPDX-License-Identifier: MIT
#pragma once
// input_edit.hpp — editing the input box, as pure functions
//
// InputState is a value (text, caret, selection); these are the edits a key
// makes to it. Offsets are bytes, always on UTF-8 character boundaries.
//
//   ui::edit::insert(in, "hi");
//   ui::edit::move(in, ui::edit::Move::home, /*select=*/true);

#include "inputbar.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace nx::kit::ui::edit {

[[nodiscard]] constexpr int prev_char(std::string_view t, int at) noexcept {
    if (at <= 0) return 0;
    --at;
    while (at > 0 && (static_cast<unsigned char>(t[static_cast<std::size_t>(at)]) & 0xC0) == 0x80) --at;
    return at;
}
[[nodiscard]] constexpr int next_char(std::string_view t, int at) noexcept {
    const int n = static_cast<int>(t.size());
    if (at >= n) return n;
    ++at;
    while (at < n && (static_cast<unsigned char>(t[static_cast<std::size_t>(at)]) & 0xC0) == 0x80) ++at;
    return at;
}
/// the start of the word before `at` (Ctrl+Left, Ctrl+W)
[[nodiscard]] constexpr int prev_word(std::string_view t, int at) noexcept {
    while (at > 0 && t[static_cast<std::size_t>(at - 1)] == ' ') --at;
    while (at > 0 && t[static_cast<std::size_t>(at - 1)] != ' ') --at;
    return at;
}
[[nodiscard]] constexpr int next_word(std::string_view t, int at) noexcept {
    const int n = static_cast<int>(t.size());
    while (at < n && t[static_cast<std::size_t>(at)] == ' ') ++at;
    while (at < n && t[static_cast<std::size_t>(at)] != ' ') ++at;
    return at;
}

/// Put the caret at `at` (the end is stored as -1, so typing keeps it there).
inline void set_caret(InputState& in, int at) noexcept { in.caret = at >= static_cast<int>(in.text.size()) ? -1 : at; }

[[nodiscard]] inline std::pair<int, int> selection(const InputState& in) noexcept {
    return std::minmax(in.sel_anchor, in.caret_at());
}
[[nodiscard]] inline std::string selected_text(const InputState& in) {
    if (!in.has_selection()) return {};
    const auto [a, b] = selection(in);
    return in.text.substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a));
}

/// Remove the selection, if any; true when there was one.
inline bool cut_selection(InputState& in) {
    if (!in.has_selection()) { in.sel_anchor = -1; return false; }
    const auto [a, b] = selection(in);
    in.text.erase(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a));
    in.sel_anchor = -1;
    set_caret(in, a);
    return true;
}

inline void insert(InputState& in, std::string_view s) {
    cut_selection(in);
    const int at = in.caret_at();
    in.text.insert(static_cast<std::size_t>(at), s);
    set_caret(in, at + static_cast<int>(s.size()));
}

inline void backspace(InputState& in, bool word = false) {
    if (cut_selection(in)) return;
    const int at = in.caret_at(), from = word ? prev_word(in.text, at) : prev_char(in.text, at);
    in.text.erase(static_cast<std::size_t>(from), static_cast<std::size_t>(at - from));
    set_caret(in, from);
}

inline void delete_forward(InputState& in) {
    if (cut_selection(in)) return;
    const int at = in.caret_at(), to = next_char(in.text, at);
    in.text.erase(static_cast<std::size_t>(at), static_cast<std::size_t>(to - at));
    set_caret(in, at);
}

enum class Move { left, right, word_left, word_right, home, end };

inline void move(InputState& in, Move how, bool select) {
    const int at = in.caret_at();
    if (!select && in.has_selection() && (how == Move::left || how == Move::right)) {
        // an arrow collapses a selection to its edge
        const auto [a, b] = selection(in);
        in.sel_anchor = -1;
        set_caret(in, how == Move::left ? a : b);
        return;
    }
    if (select && in.sel_anchor < 0) in.sel_anchor = at;
    if (!select) in.sel_anchor = -1;
    int to = at;
    switch (how) {
        case Move::left:       to = prev_char(in.text, at); break;
        case Move::right:      to = next_char(in.text, at); break;
        case Move::word_left:  to = prev_word(in.text, at); break;
        case Move::word_right: to = next_word(in.text, at); break;
        // of the line it's on
        case Move::home:       while (to > 0 && in.text[static_cast<std::size_t>(to - 1)] != '\n') --to; break;
        case Move::end:        while (to < static_cast<int>(in.text.size()) && in.text[static_cast<std::size_t>(to)] != '\n') ++to; break;
    }
    set_caret(in, to);
    if (in.sel_anchor == in.caret_at()) in.sel_anchor = -1;
}

inline void select_all(InputState& in) {
    if (in.text.empty()) return;
    in.sel_anchor = 0;
    in.caret = -1;
}

inline void clear(InputState& in) {
    in.text.clear();
    in.caret = -1;
    in.sel_anchor = -1;
    in.misspelled.clear();
}

// ── the pointer ─────────────────────────────────────────────────────────────

/// The character boundary nearest `x` on row r.
[[nodiscard]] inline int nearest_in_row(const InputState& in, int r, float x) {
    const int from = in.rows[static_cast<std::size_t>(r)], to = in.row_end(r);
    int best = from;
    float best_d = std::abs(x);
    for (int b = from + 1; b <= to; ++b) {
        if (b < to && (static_cast<unsigned char>(in.text[static_cast<std::size_t>(b)]) & 0xC0) == 0x80) continue;
        const float d = std::abs(in.xs[static_cast<std::size_t>(b)] - x);
        if (d < best_d) { best_d = d; best = b; }
    }
    return best;
}
/// Up (-1) or Down (+1) a row; false: there's none that way.
inline bool step_row(InputState& in, int dir, bool select) {
    if (in.xs.size() != in.text.size() + 1) return false;
    const int at = in.caret_at(), r = in.row_of(at) + dir;
    if (r < 0 || r >= static_cast<int>(in.rows.size())) return false;
    if (select && in.sel_anchor < 0) in.sel_anchor = at;
    if (!select) in.sel_anchor = -1;
    set_caret(in, nearest_in_row(in, r, in.xs[static_cast<std::size_t>(at)]));
    return true;
}

/// The character boundary nearest `local_x` px from the entry's left edge
/// (as the view last laid the text out: InputState::xs and shift).
[[nodiscard]] inline int caret_from_x(const InputState& in, float local_x, float local_y = 0) {
    const auto& xs = in.xs;
    const int n = static_cast<int>(in.text.size());
    if (xs.size() != in.text.size() + 1) return local_x <= in.text_left ? 0 : n;
    const int rows = static_cast<int>(in.rows.size());
    const int r = rows < 2 || in.row_h <= 0 ? 0 : std::clamp(in.top_row + static_cast<int>(std::floor((local_y - 4) / in.row_h)), 0, rows - 1);
    return nearest_in_row(in, r, local_x - in.text_left + in.shift);
}

/// The word around byte `at`: [start, end).
[[nodiscard]] inline std::pair<int, int> word_at(std::string_view t, int at) {
    const auto is_word = [&](int i) { return i >= 0 && i < static_cast<int>(t.size()) && t[static_cast<std::size_t>(i)] != ' ' && t[static_cast<std::size_t>(i)] != '\n'; };
    int a = at, b = at;
    if (!is_word(at) && is_word(at - 1)) a = b = at - 1;
    if (!is_word(a)) return {at, at};
    while (is_word(a - 1)) --a;
    while (is_word(b)) ++b;
    return {a, b};
}

/// A press in the input box: one click puts the caret there (Shift extends
/// the selection to it), a double click selects the word, a triple the line.
inline void press(InputState& in, float local_x, int count, bool extend, float local_y = 0) {
    const int at = caret_from_x(in, local_x, local_y);
    if (count >= 3) { select_all(in); return; }
    if (count == 2) {
        const auto [a, b] = word_at(in.text, at);
        in.sel_anchor = a;
        set_caret(in, b);
        return;
    }
    if (extend) {
        if (in.sel_anchor < 0) in.sel_anchor = in.caret_at();
    } else {
        in.sel_anchor = at;
    }
    set_caret(in, at);
}

/// The pointer, held down, is at `local_x`: the selection follows it.
inline void drag(InputState& in, float local_x, float local_y = 0) {
    if (in.sel_anchor < 0) in.sel_anchor = in.caret_at();
    set_caret(in, caret_from_x(in, local_x, local_y));
}

// ── history (Up / Down) ─────────────────────────────────────────────────

struct History {
    std::vector<std::string> lines;
    int at = -1;              ///< -1: not browsing
    std::string draft;        ///< what was typed before browsing

    void push(std::string line) {
        if (line.empty()) return;
        if (lines.empty() || lines.back() != line) lines.push_back(std::move(line));
        if (lines.size() > 200) lines.erase(lines.begin());
        at = -1;
    }
    /// Up (-1) or Down (+1): put that line in the box
    void step(InputState& in, int dir) {
        if (lines.empty()) return;
        if (at < 0) {
            if (dir > 0) return;
            draft = in.text;
            at = static_cast<int>(lines.size());
        }
        at = std::clamp(at + dir, 0, static_cast<int>(lines.size()));
        in.text = at == static_cast<int>(lines.size()) ? draft : lines[static_cast<std::size_t>(at)];
        if (at == static_cast<int>(lines.size())) at = -1;
        in.caret = -1;
        in.sel_anchor = -1;
    }
};

// ── nick completion (Tab) ───────────────────────────────────────────────

struct Completion {
    std::string prefix;       ///< what was typed before the first Tab
    int start = -1;           ///< where the word being completed starts
    int index = -1;           ///< which candidate is in the box
    std::vector<std::string> candidates;

    [[nodiscard]] bool active() const noexcept { return start >= 0; }
    void reset() noexcept { start = -1; index = -1; candidates.clear(); prefix.clear(); }
};

/// Complete the word before the caret from `names` (nicks, then channels,
/// then commands when the word starts with '/'); Tab again cycles. A nick
/// at the start of the line gets `suffix` (": ") after it.
inline void complete(InputState& in, Completion& c, const std::vector<std::string>& names, std::string_view suffix = ": ") {
    const auto lower = [](std::string_view s) {
        std::string r{s};
        for (char& ch : r) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return r;
    };
    if (!c.active()) {
        const int at = in.caret_at();
        const int start = prev_word(in.text, at);
        const std::string word = in.text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(at - start));
        if (word.empty()) return;
        const std::string lw = lower(word);
        for (const std::string& n : names)
            if (lower(n).starts_with(lw)) c.candidates.push_back(n);
        if (c.candidates.empty()) return;
        c.start = start;
        c.prefix = word;
        c.index = -1;
    }
    // replace what the last completion (or the typed prefix) put there
    c.index = (c.index + 1) % static_cast<int>(c.candidates.size());
    const std::string& pick = c.candidates[static_cast<std::size_t>(c.index)];
    const bool line_start = c.start == 0 && !pick.starts_with('/') && !pick.starts_with('#') && !pick.starts_with(':');
    const std::string with = pick + (line_start ? std::string{suffix} : std::string{" "});
    const int end = in.caret_at();
    in.text.replace(static_cast<std::size_t>(c.start), static_cast<std::size_t>(end - c.start), with);
    in.sel_anchor = -1;
    set_caret(in, c.start + static_cast<int>(with.size()));
}

}  // namespace nx::kit::ui::edit
