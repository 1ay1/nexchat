// SPDX-License-Identifier: MIT
// nx::tui::chat — see chat.hpp.

#include "chat.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <cstring>
#include <functional>
#include <tuple>

#include <maya/dsl.hpp>
#include <maya/style/theme.hpp>

#include "ircfmt.hpp"
#include "theme.hpp"

namespace nx::tui {

// ── ChatBuffer ──────────────────────────────────────────────────────────

/// Of the nick column: without its brackets, and with them.
static std::pair<int, int> left_width(const ChatLine& l) {
    if (l.left.empty() || l.day) return {0, 0};
    const std::string plain = parse_irc(l.left).text;
    const int wd = display_width(plain);
    return {plain.size() > 2 && plain.front() == '<' && plain.back() == '>' ? wd - 2 : wd, wd};
}

LineId ChatBuffer::add(std::string_view text, std::time_t stamp, bool hilight, ChatLine::Kind kind) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
    const auto [l, r] = split_columns(text);
    ChatLine line;
    line.id = next_id_++;
    line.stamp = stamp;
    line.left = std::string{l};
    line.right = std::string{r};
    line.hilight = hilight;
    line.kind = kind;
    lines_.push_back(std::move(line));
    // the widest nick is still known, unless it's the one that goes
    bool known = widest_at_ == version_;
    if (known) {
        const auto [bare, whole] = left_width(lines_.back());
        widest_[0] = std::max(widest_[0], bare), widest_[1] = std::max(widest_[1], whole);
    }
    while (max_ && lines_.size() > max_ + older_) {
        if (known) {
            const auto [bare, whole] = left_width(lines_.front());
            known = bare < widest_[0] && whole < widest_[1];
        }
        lines_.pop_front();
    }
    ++version_;
    if (known) widest_at_ = version_;
    return lines_.back().id;
}

void ChatBuffer::pop_top() {
    lines_.pop_front();
    if (older_) --older_;
}

void ChatBuffer::fit() {
    while (max_ && lines_.size() > max_ + older_) lines_.pop_front();
}

void ChatBuffer::add_older(std::string_view text, std::time_t stamp, ChatLine::Kind kind, bool hilight) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
    const auto [l, r] = split_columns(text);
    ChatLine line;
    line.id = lines_.empty() ? next_id_++ : lines_.front().id - 1;
    line.stamp = stamp;
    line.kind = kind;
    line.hilight = hilight;
    line.left = std::string{l};
    line.right = std::string{r};
    lines_.push_front(std::move(line));
    ++older_;
    ++version_;
}

void ChatBuffer::replace_back(std::string_view text) {
    if (lines_.empty()) return;
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
    const auto [l, r] = split_columns(text);
    ChatLine& line = lines_.back();
    line.left = std::string{l};
    line.right = std::string{r};
    line.cached_cols = -1;
    line.cached_rows.clear();
    line.cached_cells.clear();
    ++version_;
}

bool ChatBuffer::react(std::string_view who, std::string_view text, std::string_view summary) {
    for (std::size_t i = lines_.size(); i-- > 0;) {
        ChatLine& line = lines_[i];
        if (line.day || (line.kind != ChatLine::Kind::Message && line.kind != ChatLine::Kind::Own)) continue;
        if (strip_irc(std::string_view{line.right}.substr(0, line.react_at)) != text) continue;
        // "<@alice>" is alice
        const std::string left = strip_irc(line.left);
        std::string_view nick = left;
        if (nick.size() > 2 && nick.front() == '<' && nick.back() == '>') nick = nick.substr(1, nick.size() - 2);
        // "oscar bot": what a bot said
        if (nick.ends_with(" bot")) nick.remove_suffix(4);
        while (nick.size() > who.size() && std::string_view{"~&@%+!."}.find(nick.front()) != std::string_view::npos) nick.remove_prefix(1);
        if (nick != who) continue;
        if (line.react_at != std::string::npos) line.right.resize(std::min(line.react_at, line.right.size()));
        line.react_at = std::string::npos;
        if (!summary.empty()) {
            line.react_at = line.right.size();
            line.right += "\x0f   \x03" "14\x02\x02" + std::string{summary} + "\x0f";
        }
        line.cached_cols = -1;
        line.cached_rows.clear();
        line.cached_cells.clear();
        ++version_;
        return true;
    }
    return false;
}

void ChatBuffer::clear() {
    lines_.clear();
    older_ = 0;
    marker_.reset();
    ++version_;
}

int ChatBuffer::widest_left(bool brackets) const {
    if (widest_at_ != version_) {
        widest_[0] = widest_[1] = 0;
        for (const ChatLine& l : lines_) {
            const auto [bare, whole] = left_width(l);
            widest_[0] = std::max(widest_[0], bare), widest_[1] = std::max(widest_[1], whole);
        }
        widest_at_ = version_;
    }
    return widest_[brackets ? 1 : 0];
}

namespace {
int day_of(std::time_t t) {
    std::tm tm{};
    localtime_r(&t, &tm);
    return (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}
// "Tuesday, 14 October", with the year when it isn't this one
std::string day_text(std::time_t t) {
    std::tm tm{};
    localtime_r(&t, &tm);
    std::tm now{};
    const std::time_t n = std::time(nullptr);
    localtime_r(&n, &now);
    char buf[64];
    std::strftime(buf, sizeof buf, tm.tm_year == now.tm_year ? "%A, %e %B" : "%A, %e %B %Y", &tm);
    std::string date = buf;
    for (std::size_t p; (p = date.find("  ")) != std::string::npos;) date.erase(p, 1);
    return date;
}
}  // namespace

bool ChatBuffer::same_day(std::time_t a, std::time_t b) { return day_of(a) == day_of(b); }

void ChatBuffer::add_older_day(std::time_t stamp) {
    add_older(day_text(stamp), stamp);
    ChatLine& line = lines_.front();
    line.right = line.left.empty() ? line.right : line.left;
    line.left.clear();
    line.day = true;
}

void ChatBuffer::drop_top_day(std::time_t stamp) {
    if (lines_.empty() || !lines_.front().day || !same_day(lines_.front().stamp, stamp)) return;
    pop_top();
    ++version_;
}

// Before the first line of a new day; a fresh
// buffer only when it starts in the past
void ChatBuffer::add_day_if_new(std::time_t stamp) {
    if (!stamp) return;
    const int day = day_of(stamp);
    int last = 0;
    for (auto it = lines_.rbegin(); it != lines_.rend(); ++it)
        if (it->stamp) { last = day_of(it->stamp); break; }
    if (day == last) return;
    if (!last && day == day_of(std::time(nullptr))) return;
    ChatLine line;
    line.id = next_id_++;
    line.stamp = stamp;
    line.right = day_text(stamp);
    line.day = true;
    lines_.push_back(std::move(line));
    fit();
    ++version_;
}

void ChatBuffer::trim(int n) {
    if (n == 0) { clear(); return; }
    for (; n > 0 && !lines_.empty(); --n) pop_top();
    for (; n < 0 && !lines_.empty(); ++n) lines_.pop_back();
    older_ = std::min(older_, lines_.size());
    ++version_;
}

void ChatBuffer::set_max_lines(std::size_t n) {
    max_ = n;
    fit();
    ++version_;
}

// Ids only go up, but not always by one: /clear -N takes lines off the end.
std::optional<std::size_t> ChatBuffer::index_of(LineId id) const noexcept {
    const auto it = std::lower_bound(lines_.begin(), lines_.end(), id, [](const ChatLine& l, LineId want) { return l.id < want; });
    return it != lines_.end() && it->id == id ? std::optional{static_cast<std::size_t>(it - lines_.begin())} : std::nullopt;
}

std::optional<std::size_t> ChatBuffer::marker_index() const noexcept {
    if (!marker_ || lines_.empty() || *marker_ > lines_.back().id) return std::nullopt;
    if (*marker_ <= lines_.front().id) return std::nullopt;   // everything is new: no line to mark
    // the first one since, if the very first is gone
    const auto it = std::lower_bound(lines_.begin(), lines_.end(), *marker_, [](const ChatLine& l, LineId want) { return l.id < want; });
    return static_cast<std::size_t>(it - lines_.begin());
}

// ── one line ────────────────────────────────────────────────────────────

namespace {

std::uint64_t style_key(const ChatStyle& st) {
    std::uint64_t k = std::hash<std::string>{}(st.stamp_format);
    k = k * 31 + static_cast<std::uint64_t>(st.nick_width);
    k = k * 31 + static_cast<std::uint64_t>(st.measure);
    k = k * 31 + (st.show_stamp ? 1 : 0) + (st.separator ? 2 : 0) + (st.indent ? 4 : 0) + (st.brackets ? 8 : 0)
              + (st.links ? 16 : 0) + (st.quiet_status ? 32 : 0) + (st.quiet_own ? 64 : 0) + (st.markup ? 128 : 0)
              + (st.my_nick ? 256 : 0);
    k = k * 31 + std::hash<std::string>{}(st.nick);
    k = k * 31 + static_cast<std::uint64_t>(st.single_col_below) * 4 + (st.one_col == ChatStyle::OneCol::Stacked ? 1 : 0)
              + (st.head_gaps ? 2 : 0);
    // IRC colours resolve against the live theme when a line is parsed, so
    // a theme switch must reparse: the epoch is part of the key.
    k = k * 31 + maya::theme::live_epoch();
    return k;
}

std::string stamp_text(std::time_t t, const std::string& fmt) {
    if (!t) return {};
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[64];
    const std::size_t n = std::strftime(buf, sizeof buf, fmt.c_str(), &tm);
    return std::string(buf, n);
}

// The width a stamp takes, whatever the time: measured on a fixed time.
int stamp_width(const std::string& fmt);

// A narrower form of a stamp format for small views: no seconds, no
// brackets ("[%H:%M:%S]" → "%H:%M"). Formats it doesn't know stay as they are.
std::string compact_stamp(const std::string& fmt) {
    std::string f = fmt;
    // "[%H:%M:%S] " is the default: the space after it is padding, not format
    while (!f.empty() && f.back() == ' ') f.pop_back();
    while (!f.empty() && f.front() == ' ') f.erase(0, 1);
    for (const char* sec : {":%S", ".%S"})
        if (auto p = f.find(sec); p != std::string::npos) f.erase(p, 3);
    if (f.size() >= 2 && ((f.front() == '[' && f.back() == ']') || (f.front() == '(' && f.back() == ')')))
        f = f.substr(1, f.size() - 2);
    return f;
}

int stamp_width(const std::string& fmt) {
    std::tm tm{};
    tm.tm_hour = 12; tm.tm_min = 34; tm.tm_sec = 56; tm.tm_mday = 28; tm.tm_mon = 11; tm.tm_year = 99;
    char buf[64];
    const std::size_t n = std::strftime(buf, sizeof buf, fmt.c_str(), &tm);
    return display_width(std::string_view(buf, n));
}

}  // namespace

// Cells of `r[a, b)`, each tagged with its byte in the column's text.
static void tag_cells(std::vector<RowCell>& cells, const std::string& text, std::size_t a, std::size_t b,
                      RowCell::Src src) {
    for (std::size_t i = a; i < b;) {
        const int gw = glyph_width(text, i);
        for (int k = 0; k < std::max(gw, 0); ++k) cells.push_back({src, static_cast<std::uint32_t>(i)});
        i += utf8_len(static_cast<unsigned char>(text[i]));
    }
}

static void pad_cells(std::vector<RowCell>& cells, int n) {
    for (int i = 0; i < n; ++i) cells.push_back({});
}

// every whole-word `word` in r (any case, IRC nicks are) in `s`
static void mark_word(Rich& r, std::string_view word, const Style& s) {
    const std::string& t = r.text;
    auto nickch = [](unsigned char c) {
        return std::isalnum(c) || std::strchr("-_[]\\`^{}|", c) || c >= 0x80;
    };
    auto lower = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    for (std::size_t i = 0; i + word.size() <= t.size(); ++i) {
        if (i > 0 && nickch(static_cast<unsigned char>(t[i - 1]))) continue;
        bool eq = true;
        for (std::size_t k = 0; k < word.size() && eq; ++k)
            eq = lower(static_cast<unsigned char>(t[i + k])) == lower(static_cast<unsigned char>(word[k]));
        if (!eq) continue;
        const std::size_t e = i + word.size();
        if (e < t.size() && nickch(static_cast<unsigned char>(t[e]))) continue;
        r.overlay_range(i, e, s);
        i = e;
    }
}

// *bold*, _italic_, `code` as people type them: the text between gets the
// style, the marks stay (dimmed) so a copy is what was said. Only at word
// edges, so 2*3*4, snake_case and a lone * are left alone.
static void apply_markup(Rich& r) {
    const std::string& t = r.text;
    auto edge_l = [&](std::size_t i) { return i == 0 || std::strchr(" ([{\"'", t[i - 1]); };
    auto edge_r = [&](std::size_t i) { return i >= t.size() || std::strchr(" )]}\"'.,:;!?", t[i]); };
    for (std::size_t i = 0; i < t.size(); ++i) {
        const char m = t[i];
        if ((m != '*' && m != '_' && m != '`') || !edge_l(i)) continue;
        if (i + 1 >= t.size() || t[i + 1] == ' ' || t[i + 1] == m) continue;
        const std::size_t j = t.find(m, i + 1);
        if (j == std::string::npos || j == i + 1 || t[j - 1] == ' ' || !edge_r(j + 1)) continue;
        const Style s = m == '*' ? Style{}.with_bold() : m == '_' ? Style{}.with_italic() : role::code();
        r.overlay_range(i + 1, j, s);
        r.overlay_range(i, i + 1, role::muted());
        r.overlay_range(j, j + 1, role::muted());
        i = j;
    }
}

// http(s)://, ftp://, irc(s)://, mailto:, www. — up to a space, minus
// the punctuation that usually ends a sentence around it
static void mark_urls(Rich& r) {
    const std::string& t = r.text;
    auto starts = [&](std::size_t i, std::string_view p) {
        if (t.size() - i < p.size()) return false;
        for (std::size_t k = 0; k < p.size(); ++k)
            if (std::tolower(static_cast<unsigned char>(t[i + k])) != p[k]) return false;
        return true;
    };
    for (std::size_t i = 0; i < t.size();) {
        const bool word_start = i == 0 || t[i - 1] == ' ' || t[i - 1] == '(' || t[i - 1] == '<' || t[i - 1] == '"';
        std::string_view scheme;
        for (std::string_view p : {"https://", "http://", "ftp://", "ircs://", "irc://", "mailto:", "www."})
            if (word_start && starts(i, p)) { scheme = p; break; }
        if (scheme.empty()) { ++i; continue; }
        std::size_t e = i;
        while (e < t.size() && static_cast<unsigned char>(t[e]) > ' ' && t[e] != '"' && t[e] != '<' && t[e] != '>') ++e;
        while (e > i && std::strchr(".,:;!?')]}", t[e - 1])) {
            // keep a ) that closes a ( inside the URL (wikipedia)
            if (t[e - 1] == ')' && std::count(t.begin() + static_cast<long>(i), t.begin() + static_cast<long>(e), '(')
                                    >= std::count(t.begin() + static_cast<long>(i), t.begin() + static_cast<long>(e), ')')) break;
            --e;
        }
        if (e > i + scheme.size()) {
            std::string uri = t.substr(i, e - i);
            if (scheme == "www.") uri = "http://" + uri;
            if (const auto id = maya::link_id(uri)) r.overlay_range(i, e, Style{}.with_link(id).with_underline());
        }
        i = std::max(e, i + 1);
    }
}

const std::vector<Rich>& line_rows(const ChatLine& line, const ChatStyle& st, int w) {
    const std::uint64_t key = style_key(st);
    if (line.cached_cols == w && line.cached_style == key) return line.cached_rows;

    const Style dim = role::muted();
    if (line.day) {
        // ────────── Tuesday, 14 October ──────────  across the whole view
        line.plain_left.clear();
        line.plain_right = line.right;
        const std::string label = " " + line.right + " ";
        const int lw = display_width(label);
        const int side = std::max(0, (w - lw) / 2);
        std::string a, b;
        for (int i = 0; i < side; ++i) a += "─";
        for (int i = 0; i < w - side - lw; ++i) b += "─";
        Rich row{a, role::rule()};
        row.append(label, dim.with_bold());
        row.append(b, role::rule());
        line.cached_rows = {row.fit(w)};
        line.cached_cells = {std::vector<RowCell>(static_cast<std::size_t>(std::max(w, 0)))};
        line.cached_cols = w;
        line.cached_style = key;
        return line.cached_rows;
    }
    Rich left = parse_irc(line.left);
    // a system line (joins, modes, the MOTD…) puts a lone "*" in the nick
    // column: a centred dot in the same colour reads as status, not a nick
    if (left.text == "*" && left.runs.size() == 1) {
        const Style s = left.runs[0].style;
        left = Rich{"•", s};
    }
    // "<nick>": the brackets are the GUI's way of saying "a message"; the
    // column already says it, so they're dropped (tui.conf brackets=1
    // keeps them)
    if (!st.brackets && left.text.size() > 2 && left.text.front() == '<' && left.text.back() == '>')
        left = left.slice(1, left.text.size() - 1);
    Rich right = parse_irc(line.right);
    if (line.hilight) right.overlay(Style{}.with_bold());
    // what happened (joins, modes, the topic, server text) steps back so
    // what people said reads first; its own colours (a nick, a channel)
    // stay, just the plain words go muted
    using K = ChatLine::Kind;
    if (st.quiet_status && line.kind == K::Status && !line.hilight) {
        // plain words take the muted colour; coloured ones keep theirs
        for (auto& r : right.runs) if (!r.style.fg) r.style.fg = dim.fg;
        for (auto& r : left.runs) if (!r.style.fg) r.style.fg = dim.fg;
    }
    // a /me: italic, as it's narrated
    if (line.kind == K::Action) right.overlay(Style{}.with_italic());
    // our own lines: the nick column quieter, so others' stand out
    if (line.kind == K::Own && st.quiet_own) left.overlay(Style{}.with_dim());
    // *bold*, _italic_ and `code` as people type them
    if (st.markup && (line.kind == K::Message || line.kind == K::Own || line.kind == K::Action))
        apply_markup(right);
    // your nick where someone else says it: in the accent colour, so a
    // mention is found at a glance in a busy channel
    if (st.my_nick && !st.nick.empty() && line.kind != K::Own && line.kind != K::Status)
        mark_word(right, st.nick, role::hilight());
    // URLs: an OSC 8 link each (and underlined), so a click in a terminal
    // that can opens it; other terminals see plain underlined text
    if (st.links) mark_urls(right);
    line.plain_left = left.text;
    line.plain_right = right.text;

    Rich stamp;
    int stamp_w = 0;
    // the responsive tiers, from wide to narrow:
    //  1. stamp │ nick │ text, the text kept to a readable measure
    //  2. the stamp goes first (time matters least) when the text would
    //     drop under 40 columns
    //  3. then the nick column gives way, down to 8 (a long nick …)
    //  4. under 24 columns of text: stacked, the nick (and time) on a
    //     line of its own, the message under it, indented
    const int sep_w = st.separator ? 3 : 1;           // " │ " or " "
    // under 100 columns the stamp drops its seconds (and brackets): the
    // time still reads, and the text gets five more columns
    const std::string fmt = w < 100 ? compact_stamp(st.stamp_format) : st.stamp_format;
    const int full_stamp = st.show_stamp ? stamp_width(fmt) + 1 : 0;
    const bool stamp_fits = w - full_stamp - sep_w - st.nick_width >= 40 || w - full_stamp - sep_w - 8 >= 40;
    if (st.show_stamp && stamp_fits) {
        stamp_w = stamp_width(fmt);
        stamp = Rich{stamp_text(line.stamp, fmt), dim}.pad_right(stamp_w).take(stamp_w);
        stamp.append(" ");
        stamp_w += 1;
    }

    std::vector<Rich> rows;
    std::vector<std::vector<RowCell>> cells;
    int nick_w = st.nick_width;
    // the nick column gives way to the text: never more than a fifth of
    // the row, and down to 8 when the text would be under 40
    nick_w = std::min(nick_w, std::max(8, w / 5));
    if (w - stamp_w - sep_w - nick_w < 40 && nick_w > 8)
        nick_w = std::clamp(w - stamp_w - sep_w - 40, 8, nick_w);
    // a long line on a wide screen reads badly: the text keeps a measure
    // (st.measure columns), the rest of the row stays empty
    const int room_w = w - stamp_w - nick_w - sep_w;
    const int text_w = std::min(room_w, st.measure > 0 ? st.measure : w);

    // Thin terminal (a phone, a split pane): one column, no side columns at
    // all. "16:04 alice hey there…" flows as running text and wraps at the
    // full width, the nick bold and the time dim; what happened reads
    // "16:05 • bob joined". Every line starts at column 0.
    const bool one_col = st.single_col_below > 0 && w < st.single_col_below;
    if (one_col && st.one_col == ChatStyle::OneCol::Stacked && !left.empty() && left.text != "•") {
        // Stacked: only the text here, indented 2 and wrapped under itself;
        // the "nick ─── time" header above it is the view's (rows_at), so a
        // run of one person's lines shares one
        for (auto [a, b] : wrap_spans(right, std::max(w - 2, 1))) {
            Rich row{"  "};
            row.append(right.slice(a, b));
            rows.push_back(std::move(row));
            std::vector<RowCell> c;
            pad_cells(c, 2);
            tag_cells(c, right.text, a, b, RowCell::Right);
            cells.push_back(std::move(c));
        }
    } else if (one_col && st.one_col == ChatStyle::OneCol::Stacked) {
        // Stacked, what happened: "• text" dim, the time at the right edge
        // of its first row
        const std::string when = st.show_stamp && line.stamp ? stamp_text(line.stamp, compact_stamp(st.stamp_format)) : "";
        const int tw = when.empty() ? 0 : display_width(when) + 1;
        bool first = true;
        for (auto [a, b] : wrap_spans(right, std::max(w - 2 - tw, 1))) {
            Rich row = first ? (left.empty() ? Rich{" "} : left) : Rich{" "};
            row.append(" ");
            row.append(right.slice(a, b));
            std::vector<RowCell> c;
            if (first && !left.empty()) tag_cells(c, left.text, 0, left.text.size(), RowCell::Left);
            else pad_cells(c, 1);
            pad_cells(c, 1);
            tag_cells(c, right.text, a, b, RowCell::Right);
            if (first && tw) {
                row = row.pad_right(w - tw + 1);
                pad_cells(c, std::max(0, row.width() - static_cast<int>(c.size())));
                row.append(when, dim);
            }
            rows.push_back(std::move(row));
            cells.push_back(std::move(c));
            first = false;
        }
    } else if (one_col || text_w < 12) {
        Rich all;
        std::size_t left_at = 0;
        if (st.show_stamp && line.stamp) {
            all.append(stamp_text(line.stamp, compact_stamp(st.stamp_format)), dim);
            all.append(" ");
        }
        if (!left.empty()) {
            left_at = all.text.size();
            Rich nick = left;
            if (left.text != "•") nick.overlay(Style{}.with_bold());
            all.append(nick);
            all.append(" ");
        }
        const std::size_t right_at = all.text.size();
        all.append(right);
        for (auto [a, b] : wrap_spans(all, std::max(w, 1))) {
            rows.push_back(all.slice(a, b));
            std::vector<RowCell> c;
            for (std::size_t i = a; i < b;) {
                RowCell rc;
                if (i >= right_at) rc = {RowCell::Right, static_cast<std::uint32_t>(i - right_at)};
                else if (!left.empty() && i >= left_at && i < left_at + left.text.size())
                    rc = {RowCell::Left, static_cast<std::uint32_t>(i - left_at)};
                for (int k = 0; k < std::max(glyph_width(all.text, i), 0); ++k) c.push_back(rc);
                i += utf8_len(static_cast<unsigned char>(all.text[i]));
            }
            cells.push_back(std::move(c));
        }
    } else {
        const bool cut = left.width() > nick_w;
        Rich nick = cut ? left.take(nick_w - 1) : left;
        if (cut) nick.append("…", left.runs.empty() ? Style{} : left.runs.back().style);
        const int nick_pad = nick_w - nick.width();
        // indent on: right-aligned against the │; off: flush left
        nick = st.indent ? nick.pad_left(nick_w) : nick.pad_right(nick_w);
        // the separator: │ dim; a line that mentions you gets a bright ┃
        Rich sep = line.hilight && st.separator
                       ? [] { Rich s{" "}; s.append("┃", role::hilight()); s.append(" "); return s; }()
                       : Rich{st.separator ? " │ " : " ", dim};
        Rich blank = Rich{}.pad_right(stamp_w + nick_w);

        const auto spans = wrap_spans(right, text_w);
        rows.reserve(spans.size());
        for (std::size_t i = 0; i < spans.size(); ++i) {
            Rich row = i == 0 ? stamp : Rich{};
            std::vector<RowCell> c;
            pad_cells(c, stamp_w);
            if (i == 0) {
                row.append(nick);
                if (st.indent) pad_cells(c, nick_pad);
                tag_cells(c, left.text, 0, cut ? left.take(nick_w - 1).text.size() : left.text.size(), RowCell::Left);
                if (cut) pad_cells(c, 1);
                if (!st.indent) pad_cells(c, nick_pad);
            } else {
                row.append(blank);
                pad_cells(c, nick_w);
            }
            row.append(sep);
            pad_cells(c, sep_w);
            row.append(right.slice(spans[i].first, spans[i].second));
            tag_cells(c, right.text, spans[i].first, spans[i].second, RowCell::Right);
            rows.push_back(std::move(row));
            cells.push_back(std::move(c));
        }
    }
    line.stacked = one_col && st.one_col == ChatStyle::OneCol::Stacked && !left.empty() && left.text != "•";
    line.cached_rows = std::move(rows);
    line.cached_cells = std::move(cells);
    line.cached_cols = w;
    line.cached_style = key;
    return line.cached_rows;
}

maya::Element stack_rows(const std::vector<Rich>& rows) {
    std::vector<maya::Element> els;
    els.reserve(rows.size());
    for (const auto& r : rows) els.push_back(r.element());
    return maya::dsl::v(std::move(els)).build();
}

// ── ChatView ────────────────────────────────────────────────────────────

namespace {

Rich marker_row(int w) {
    // ─────────── new ──  (the read marker: what came while you were away)
    const char* tag = " new ";
    const int tw = 5;
    if (w < tw + 6) {
        std::string s;
        for (int i = 0; i < w; ++i) s += "─";
        return Rich{s, role::marker()};
    }
    std::string a, b = "──";
    for (int i = 0; i < w - tw - 2; ++i) a += "─";
    Rich r{a, role::marker()};
    r.append(tag, role::marker().with_bold());
    r.append(b, role::marker());
    return r;
}

// A position in the buffer by display row: line li, row ri within it
// (the read marker, when it sits above line li, is that line's row 0).
struct Cursor {
    const ChatBuffer& buf;
    const ChatStyle&  st;
    int               w;
    std::optional<std::size_t> marker;
    std::size_t li = 0;
    int         ri = 0;

    Cursor(const ChatBuffer& b, const ChatStyle& s, int w_)
        : buf(b), st(s), w(w_), marker(s.show_marker ? b.marker_index() : std::nullopt) {}

    // a blank row above a line that came after the talk paused (not the
    // first, not after a day separator or under the read marker: those
    // mark the break already)
    bool gap(std::size_t i) const {
        if (!st.pause_gap || i == 0 || marker == i) return false;
        const ChatLine& L = buf[i];
        const ChatLine& P = buf[i - 1];
        return !L.day && !P.day && L.stamp && P.stamp && L.stamp - P.stamp >= st.pause_gap;
    }
    // Stacked one-column view: a stacked line that starts a new run (another
    // person, or a pause of 5 minutes) gets a "nick ─── time" header row,
    // and a blank row above it when something comes before
    bool head(std::size_t i) const {
        const ChatLine& L = buf[i];
        (void)line_rows(L, st, w);
        if (!L.stacked) return false;
        if (i == 0 || marker == i || st.stamp_repeat) return true;
        const ChatLine& P = buf[i - 1];
        if (P.day) return true;
        (void)line_rows(P, st, w);
        using K = ChatLine::Kind;
        return !(P.stacked && P.kind == L.kind && (L.kind == K::Message || L.kind == K::Own)
                 && L.plain_left == P.plain_left && L.stamp >= P.stamp && L.stamp - P.stamp < 300);
    }
    // the blank row above a header, when asked for (not at the top, not under
    // the marker or a day line, not when the pause gap is already there)
    bool head_gap(std::size_t i) const {
        return st.head_gaps && head(i) && i > 0 && marker != i && !buf[i - 1].day && !gap(i);
    }
    Rich head_row(std::size_t i) const {
        const ChatLine& L = buf[i];
        Rich nick = parse_irc(L.left);
        if (!st.brackets && nick.text.size() > 2 && nick.text.front() == '<' && nick.text.back() == '>')
            nick = nick.slice(1, nick.text.size() - 1);
        nick.overlay(Style{}.with_bold());
        if (L.kind == ChatLine::Kind::Own && st.quiet_own) nick.overlay(Style{}.with_dim());
        const std::string when = st.show_stamp && L.stamp ? stamp_text(L.stamp, compact_stamp(st.stamp_format)) : "";
        const int tw = when.empty() ? 0 : display_width(when);
        // "alice ───────────── 16:04": the rule ties the two ends together
        if (nick.width() > w - tw - 4) nick = nick.take(std::max(1, w - tw - 5)), nick.append("…");
        Rich row = nick;
        row.append(" ");
        std::string rule;
        for (int k = row.width(); k < w - tw - 1; ++k) rule += "─";
        row.append(rule, role::rule());
        if (tw) { row.append(" "); row.append(when, role::muted()); }
        return row.fit(w);
    }
    int extra(std::size_t i) const {
        return (marker == i ? 1 : 0) + (gap(i) ? 1 : 0) + (head_gap(i) ? 1 : 0) + (head(i) ? 1 : 0);
    }

    int count(std::size_t i) const {
        return static_cast<int>(line_rows(buf[i], st, w).size()) + extra(i);
    }
    Rich row() const {
        int r = ri;
        if (marker == li) {
            if (r == 0) return marker_row(w);
            --r;
        }
        if (gap(li)) {
            if (r == 0) return Rich{}.pad_right(w);
            --r;
        }
        if (head_gap(li)) {
            if (r == 0) return Rich{}.pad_right(w);
            --r;
        }
        if (head(li)) {
            if (r == 0) return head_row(li);
            --r;
        }
        return line_rows(buf[li], st, w)[static_cast<std::size_t>(r)];
    }
    bool up() {
        if (ri > 0) { --ri; return true; }
        if (li == 0) return false;
        --li; ri = count(li) - 1;
        return true;
    }
    bool down() {
        if (ri < count(li) - 1) { ++ri; return true; }
        if (li + 1 >= buf.size()) return false;
        ++li; ri = 0;
        return true;
    }
    bool at_end() const { return li == buf.size() - 1 && ri == count(li) - 1; }
};

}  // namespace

// Put the cursor on the view's bottom row.
static void seek_bottom(Cursor& c, const std::optional<std::pair<LineId, int>>& anchor) {
    c.li = c.buf.size() - 1;
    c.ri = c.count(c.li) - 1;
    if (!anchor) return;
    if (auto idx = c.buf.index_of(anchor->first)) {
        c.li = *idx;
        c.ri = std::clamp(anchor->second, 0, c.count(c.li) - 1);
    } else {
        c.li = 0;                                   // trimmed away: hold at the top
        c.ri = 0;
    }
}

std::vector<Rich> ChatView::rows(const ChatBuffer& buf, const ChatStyle& st_in, int w, int h) const {
    // the nick column is as wide as the widest nick in the buffer (no wider
    // than the configured nick_width, never under 4): a channel of short
    // nicks doesn't waste a gutter of space
    ChatStyle st = st_in;
    if (st.fit_nicks) st.nick_width = std::clamp(buf.widest_left(st.brackets), 4, st_in.nick_width);
    // A scrollbar column on the right once there's more than a screen: the
    // text is laid out a column narrower so it never sits under the bar.
    // (Every line's row count would cost a wrap of the whole buffer per
    // frame; the bar measures in lines instead, which is what it shows.)
    bool bar = false;
    if (w >= 20 && h > 0 && !buf.empty()) {
        std::size_t rows_seen = 0;
        for (std::size_t i = buf.size(); i-- > 0 && rows_seen <= static_cast<std::size_t>(h);)
            rows_seen += line_rows(buf[i], st, w - 1).size();
        bar = rows_seen > static_cast<std::size_t>(h) || anchor_.has_value();
    }
    std::vector<Rich> out = rows_at(buf, st, bar ? w - 1 : w, h);
    thumb_ = {0, 0};
    if (!bar) return out;
    for (auto& r : out) r = r.pad_right(w - 1);
    // in lines: the bottom line's place in the buffer
    std::size_t bottom = buf.size() - 1, top = bottom;
    for (const RowSrc& s : drawn_)
        if (s.line) { if (auto i = buf.index_of(s.line)) { top = std::min(top, *i); } }
    if (!drawn_.empty() && drawn_.back().line)
        if (auto i = buf.index_of(drawn_.back().line)) bottom = *i;
    const int total = static_cast<int>(buf.size());
    const int seen = std::max(1, static_cast<int>(bottom - top) + 1);
    // scale lines onto the h rows
    const int thumb_h = std::clamp(h * seen / std::max(1, total), 1, h);
    const int last = std::max(1, total - seen);
    const int thumb_y = (h - thumb_h) * std::clamp(static_cast<int>(top), 0, last) / last;
    thumb_ = {thumb_y, thumb_h};
    if (bar_outside) {
        // the owner draws it (on the pane divider): the text keeps the width
        last_w_ = w;
        return rows_at(buf, st, w, h);
    }
    const Style thumb = role::muted();
    for (int r = 0; r < h; ++r) {
        const bool on = r >= thumb_y && r < thumb_y + thumb_h;
        out[static_cast<std::size_t>(r)].append(on ? "▐" : " ", on ? thumb : Style{});
    }
    last_w_ = w - 1;   // hits and scrolling use the text's width
    return out;
}

std::vector<Rich> ChatView::rows_at(const ChatBuffer& buf, const ChatStyle& st, int w, int h) const {
    last_w_ = w; last_h_ = h; last_style_ = st;
    std::vector<Rich> out;
    drawn_.assign(static_cast<std::size_t>(std::max(h, 0)), RowSrc{});
    if (h <= 0) return out;
    if (buf.empty()) { out.resize(static_cast<std::size_t>(h)); return out; }

    Cursor c{buf, st, w};
    seek_bottom(c, anchor_ ? std::optional{std::pair{anchor_->line, anchor_->row}} : std::nullopt);

    // Selection bounds, in buffer order: (line index, in_left ? 0 : 1, byte).
    auto key_of = [&](const Hit& x) -> std::optional<std::tuple<std::size_t, int, std::size_t>> {
        auto i = buf.index_of(x.line);
        if (!i) return std::nullopt;
        return std::tuple{*i, x.in_left ? 0 : 1, x.byte};
    };
    std::optional<std::tuple<std::size_t, int, std::size_t>> s0, s1;
    if (has_selection()) {
        s0 = key_of(*sel_a_);
        s1 = key_of(*sel_b_);
        if (s0 && s1 && *s1 < *s0) std::swap(s0, s1);
        if (!s0 || !s1) s0.reset();
    }

    std::vector<Rich> rev;
    std::vector<RowSrc> rsrc;
    rev.reserve(static_cast<std::size_t>(h));
    do {
        Rich row = c.row();
        RowSrc src;
        src.line = buf[c.li].id;
        const int r = c.ri - c.extra(c.li);
        src.marker = r < 0;
        if (r == -1 && c.head(c.li)) {
            // the "nick ─── time" header: its nick cells are the nick column's,
            // so a click / right-click there finds the nick
            const ChatLine& L = buf[c.li];
            const std::string& pl = L.plain_left;
            std::size_t b0 = 0, b1 = pl.size();
            if (!st.brackets && pl.size() > 2 && pl.front() == '<' && pl.back() == '>') b0 = 1, b1 = pl.size() - 1;
            std::vector<RowCell> cells(static_cast<std::size_t>(std::max(w, 0)));
            std::size_t x = 0;
            for (std::size_t bi = b0; bi < b1 && x < cells.size();) {
                std::size_t n = 1;
                while (bi + n < b1 && (static_cast<unsigned char>(pl[bi + n]) & 0xC0) == 0x80) ++n;
                const int cw = std::max(1, display_width(std::string_view(pl).substr(bi, n)));
                for (int k = 0; k < cw && x < cells.size(); ++k) cells[x++] = {RowCell::Left, static_cast<std::uint32_t>(bi)};
                bi += n;
            }
            src.cells = std::move(cells);
            src.marker = false;
        }
        if (r >= 0) {
            const auto& cells = buf[c.li].cached_cells;
            if (static_cast<std::size_t>(r) < cells.size()) src.cells = cells[static_cast<std::size_t>(r)];
        }
        // (in the one-column view every line says when and who: a blank
        // there would read as a stray indent)
        const bool one_col = st.single_col_below > 0 && w < st.single_col_below;
        // the stamp only where it changes: a line in the same minute as
        // the one above shows a blank (quieter, and the times that do show
        // mark where the talk paused); a hovered line shows its own
        bool stamp_blanked = !st.show_stamp;   // no stamps: nothing ties the nick
        if (!one_col && r == 0 && st.show_stamp && !st.stamp_repeat && c.li > 0 && !buf[c.li].day && !buf[c.li - 1].day
            && (!hover_ || hover_->line != src.line) && c.marker != c.li) {
            // the format as drawn at this width (line_rows shortens it)
            const std::string fmt = w < 100 ? compact_stamp(st.stamp_format) : st.stamp_format;
            const std::string here = stamp_text(buf[c.li].stamp, fmt);
            // the same minute counts as unchanged, seconds or not: a stamp
            // with seconds would otherwise differ on almost every line
            const auto minute = [](std::time_t t) { return t / 60; };
            // (a narrow view drops the stamp column: then there's nothing to blank)
            if (here.empty() || row.text.rfind(here, 0) != 0) stamp_blanked = true;
            else if (minute(buf[c.li].stamp) == minute(buf[c.li - 1].stamp)) {
                const int sw = stamp_width(fmt);
                Rich blanked = Rich{}.pad_right(sw);
                blanked.append(row.slice(row.take(sw).text.size()));
                row = std::move(blanked);
                stamp_blanked = true;
            }
        }
        // the same person again within 5 minutes: the nick goes blank too,
        // so a run of lines reads as one block (hover shows it). Not when
        // the time shows: a time with no one next to it reads as a glitch
        if (!one_col && stamp_blanked && r == 0 && !st.stamp_repeat && c.li > 0 && !buf[c.li].day && !buf[c.li - 1].day
            && (!hover_ || hover_->line != src.line) && c.marker != c.li) {
            const ChatLine& L = buf[c.li];
            const ChatLine& P = buf[c.li - 1];
            if (P.cached_cols < 0) (void)line_rows(P, st, w);
            using K = ChatLine::Kind;
            const bool msg = L.kind == K::Message || L.kind == K::Own;
            if (msg && P.kind == L.kind && L.plain_left == P.plain_left && L.stamp - P.stamp < 300 && L.stamp >= P.stamp) {
                // the nick's cells (RowCell::Left) become blanks
                std::size_t from = 0, to = 0;
                for (std::size_t i = 0; i < src.cells.size(); ++i)
                    if (src.cells[i].src == RowCell::Left) { if (!to) from = i; to = i + 1; }
                if (to > from) {
                    const std::size_t b0 = row.take(static_cast<int>(from)).text.size();
                    const std::size_t b1 = row.take(static_cast<int>(to)).text.size();
                    Rich g = row.slice(0, b0);
                    g.append(Rich{}.pad_right(static_cast<int>(to - from)));
                    g.append(row.slice(b1));
                    row = std::move(g);
                }
            }
        }
        // Paint the selected cells, and the find matches.
        const bool finding = !find_.empty() && !src.marker;
        std::vector<Match> on_line;
        if (finding) {
            const ChatLine& L = buf[c.li];
            find_in(L.plain_right, L.id, on_line);
        }
        const bool hovering = hover_ && hover_->line == src.line && !src.marker;
        if ((s0 || !on_line.empty() || hovering) && !src.marker) {
            Rich painted;
            std::size_t cell = 0;
            for (std::size_t i = 0; i < row.text.size();) {
                const std::size_t n = utf8_len(static_cast<unsigned char>(row.text[i]));
                const int gw = std::max(glyph_width(row.text, i), 0);
                bool sel = false, hov = false;
                int found = 0;   // 1 a match, 2 the current one
                if (cell < src.cells.size() && src.cells[cell].src != RowCell::None) {
                    const bool left = src.cells[cell].src == RowCell::Left;
                    const auto byte = static_cast<std::size_t>(src.cells[cell].byte);
                    hov = hovering && hover_->in_left == left && byte >= hover_->begin && byte < hover_->end;
                    if (s0) {
                        const auto k = std::tuple{c.li, left ? 0 : 1, byte};
                        sel = k >= *s0 && k < *s1;
                    }
                    if (!left)
                        for (const Match& m : on_line)
                            if (byte >= m.byte && byte < m.byte + m.len) {
                                const bool cur = find_cur_ && find_cur_->line == m.line && find_cur_->byte == m.byte;
                                if (cur || find_opts_.all) found = std::max(found, cur ? 2 : 1);
                            }
                }
                Rich g = row.slice(i, i + n);
                if (sel) g.replace_colors(role::selected());
                else if (found == 2) { g.replace_colors(role::found_current()); g.overlay(Style{}.with_bold().with_underline()); }
                else if (found == 1) g.replace_colors(role::found());
                if (hov) g.overlay(Style{}.with_underline());
                painted.append(g);
                cell += static_cast<std::size_t>(gw);
                i += n;
            }
            row = std::move(painted);
        }
        rev.push_back(std::move(row));
        rsrc.push_back(std::move(src));
    } while (static_cast<int>(rev.size()) < h && c.up());

    // Short buffer: the text sits at the bottom, blank rows above it.
    const std::size_t blank = static_cast<std::size_t>(h) - rev.size();
    out.resize(blank);
    out.insert(out.end(), rev.rbegin(), rev.rend());
    for (std::size_t i = 0; i < rsrc.size(); ++i) drawn_[blank + i] = std::move(rsrc[rsrc.size() - 1 - i]);
    return out;
}

std::optional<ChatView::Hit> ChatView::hit(int x, int y) const {
    if (y < 0 || static_cast<std::size_t>(y) >= drawn_.size()) return std::nullopt;
    const RowSrc& r = drawn_[static_cast<std::size_t>(y)];
    if (r.marker || r.cells.empty()) return std::nullopt;
    if (x < 0) x = 0;
    // Past the end of the row: the end of the text on it (a drag past the
    // edge selects to the end of the line, as in the window).
    if (static_cast<std::size_t>(x) >= r.cells.size()) {
        for (std::size_t i = r.cells.size(); i-- > 0;)
            if (r.cells[i].src != RowCell::None) {
                const bool left = r.cells[i].src == RowCell::Left;
                return Hit{r.line, left, r.cells[i].byte + 1u};
            }
        return std::nullopt;
    }
    const RowCell& c = r.cells[static_cast<std::size_t>(x)];
    if (c.src == RowCell::None) {
        // Padding before the text column: the start of the row's text.
        for (std::size_t i = static_cast<std::size_t>(x); i < r.cells.size(); ++i)
            if (r.cells[i].src == RowCell::Right) return Hit{r.line, false, r.cells[i].byte};
        return std::nullopt;
    }
    return Hit{r.line, c.src == RowCell::Left, c.byte};
}

std::optional<ChatView::Word> ChatView::word_at(const ChatBuffer& buf, const Hit& h) {
    auto i = buf.index_of(h.line);
    if (!i) return std::nullopt;
    const ChatLine& line = buf[*i];
    const std::string& t = h.in_left ? line.plain_left : line.plain_right;
    if (h.byte >= t.size() || t[h.byte] == ' ') return std::nullopt;
    std::size_t a = h.byte, b = h.byte;
    while (a > 0 && t[a - 1] != ' ') --a;
    while (b < t.size() && t[b] != ' ') ++b;
    // Trim the punctuation around a word: <nick>, (url), "quoted", trailing ,.:;!?
    auto trim_l = [&](char ch) { return ch == '<' || ch == '(' || ch == '[' || ch == '"' || ch == '\''; };
    auto trim_r = [&](char ch) {
        return ch == '>' || ch == ')' || ch == ']' || ch == '"' || ch == '\'' || ch == ',' || ch == '.'
            || ch == ':' || ch == ';' || ch == '!' || ch == '?';
    };
    while (a < b && trim_l(t[a])) ++a;
    while (b > a && trim_r(t[b - 1])) --b;
    // The nick column carries the mode prefix too: <@alice> is alice.
    if (h.in_left) while (a < b && std::string_view("~&@%+").find(t[a]) != std::string_view::npos) ++a;
    if (a >= b) return std::nullopt;
    return Word{t.substr(a, b - a), a, b};
}

bool ChatView::set_hover(const ChatBuffer& buf, std::optional<Hit> h, bool linkish) {
    std::optional<HoverSpan> want;
    if (h && linkish)
        if (auto w = word_at(buf, *h)) want = HoverSpan{h->line, h->in_left, w->begin, w->end};
    const bool same = (!want && !hover_)
                   || (want && hover_ && want->line == hover_->line && want->in_left == hover_->in_left
                       && want->begin == hover_->begin && want->end == hover_->end);
    hover_ = want;
    return !same;
}

void ChatView::select_word(const ChatBuffer& buf, const Hit& h) {
    if (auto w = word_at(buf, h)) {
        sel_a_ = Hit{h.line, h.in_left, w->begin};
        sel_b_ = Hit{h.line, h.in_left, w->end};
    }
}

void ChatView::select_line(const ChatBuffer& buf, const Hit& h) {
    auto i = buf.index_of(h.line);
    if (!i) return;
    sel_a_ = Hit{h.line, true, 0};
    sel_b_ = Hit{h.line, false, buf[*i].plain_right.size()};
}

std::string ChatView::selection_text(const ChatBuffer& buf) const {
    if (!has_selection()) return {};
    auto ia = buf.index_of(sel_a_->line), ib = buf.index_of(sel_b_->line);
    if (!ia || !ib) return {};
    auto key = [](std::size_t li, const Hit& x) { return std::tuple{li, x.in_left ? 0 : 1, x.byte}; };
    Hit a = *sel_a_, b = *sel_b_;
    std::size_t la = *ia, lb = *ib;
    if (key(lb, b) < key(la, a)) { std::swap(a, b); std::swap(la, lb); }

    std::string out;
    for (std::size_t li = la; li <= lb; ++li) {
        const ChatLine& line = buf[li];
        if (line.cached_cols < 0) (void)line_rows(line, last_style_, last_w_);
        // The line's text as copied: "nick text", without the tab.
        auto part = [&](bool left, std::size_t from, std::size_t to) {
            const std::string& t = left ? line.plain_left : line.plain_right;
            to = std::min(to, t.size());
            if (from < to) out.append(t, from, to - from);
        };
        const bool first = li == la, last = li == lb;
        const int from_col = first ? (a.in_left ? 0 : 1) : 0;
        const int to_col = last ? (b.in_left ? 0 : 1) : 1;
        for (int col = from_col; col <= to_col; ++col) {
            const bool left = col == 0;
            const std::size_t f = (first && col == from_col) ? a.byte : 0;
            const std::size_t t = (last && col == to_col) ? b.byte : std::string::npos;
            part(left, f, t);
            if (left && col < to_col && !line.plain_left.empty()) out += ' ';
        }
        if (li < lb) out += '\n';
    }
    return out;
}

// ── find ─────────────────────────────────────────────────────────────────────────

bool ChatView::set_find(std::string needle, FindOpts o) {
    if (needle == find_ && o.match_case == find_opts_.match_case && o.regex == find_opts_.regex && o.all == find_opts_.all)
        return !find_opts_.regex || find_.empty() || find_re_;
    const bool same = needle == find_ && o.match_case == find_opts_.match_case && o.regex == find_opts_.regex;
    find_ = std::move(needle);
    find_opts_ = o;
    find_re_.reset();
    if (!same) find_cur_.reset();
    if (o.regex && !find_.empty()) {
        try {
            auto f = std::regex::ECMAScript | (o.match_case ? std::regex::flag_type{} : std::regex::icase);
            find_re_ = std::make_shared<const std::regex>(find_, f);
        } catch (const std::regex_error&) {
            return false;
        }
    }
    return true;
}

void ChatView::find_in(std::string_view t, LineId id, std::vector<Match>& out) const {
    if (find_.empty()) return;
    if (find_opts_.regex) {
        if (!find_re_) return;
        for (auto it = std::cregex_iterator(t.data(), t.data() + t.size(), *find_re_); it != std::cregex_iterator(); ++it) {
            if (it->length(0) == 0) continue;           // "a*" and the like: nothing to show
            out.push_back({id, static_cast<std::size_t>(it->position(0)), static_cast<std::size_t>(it->length(0))});
        }
        return;
    }
    if (t.size() < find_.size()) return;
    auto low = [](unsigned char ch) { return static_cast<unsigned char>(std::tolower(ch)); };
    const bool mc = find_opts_.match_case;
    for (std::size_t i = 0; i + find_.size() <= t.size();) {
        std::size_t k = 0;
        while (k < find_.size()
               && (mc ? t[i + k] == find_[k]
                      : low(static_cast<unsigned char>(t[i + k])) == low(static_cast<unsigned char>(find_[k]))))
            ++k;
        if (k == find_.size()) { out.push_back({id, i, find_.size()}); i += find_.size(); }
        else ++i;
    }
}

std::vector<ChatView::Match> ChatView::find_all(const ChatBuffer& buf) const {
    std::vector<Match> out;
    if (find_.empty()) return out;
    for (std::size_t li = 0; li < buf.size(); ++li) {
        const ChatLine& line = buf[li];
        if (line.cached_cols < 0) (void)line_rows(line, last_style_, std::max(last_w_, 20));
        find_in(line.plain_right, line.id, out);
    }
    return out;
}

bool ChatView::find_step(const ChatBuffer& buf, int dir) {
    const auto all = find_all(buf);
    if (all.empty()) { find_cur_.reset(); return false; }
    std::size_t at = all.size() - 1;                       // dir 0: the newest
    if (find_cur_ && dir != 0) {
        auto it = std::find_if(all.begin(), all.end(), [&](const Match& m) {
            return m.line == find_cur_->line && m.byte == find_cur_->byte;
        });
        if (it != all.end()) {
            const auto i = static_cast<std::size_t>(it - all.begin());
            at = dir < 0 ? (i == 0 ? all.size() - 1 : i - 1) : (i + 1 == all.size() ? 0 : i + 1);
        } else {
            // its line was trimmed: the newest older (or the oldest newer) one
            at = dir < 0 ? all.size() - 1 : 0;
        }
    }
    find_cur_ = all[at];
    reveal(buf, all[at].line);
    return true;
}

std::pair<int, int> ChatView::find_count(const ChatBuffer& buf) const {
    const auto all = find_all(buf);
    int cur = 0;
    if (find_cur_)
        for (std::size_t i = 0; i < all.size(); ++i)
            if (all[i].line == find_cur_->line && all[i].byte == find_cur_->byte) cur = static_cast<int>(i) + 1;
    return {cur, static_cast<int>(all.size())};
}

void ChatView::reveal(const ChatBuffer& buf, LineId id) {
    auto idx = buf.index_of(id);
    if (!idx || last_h_ <= 0) return;
    // already on screen: leave the view where it is
    for (const RowSrc& r : drawn_) if (r.line == id && !r.cells.empty()) return;
    // its last row half a screen up from the bottom
    Cursor c{buf, last_style_, last_w_};
    c.li = *idx;
    c.ri = c.count(c.li) - 1;
    for (int i = 0; i < last_h_ / 2 && c.down(); ++i) {}
    if (c.at_end()) anchor_.reset();
    else anchor_ = Anchor{buf[c.li].id, c.ri};
}

void ChatView::scroll(const ChatBuffer& buf, int rows) {
    if (buf.empty() || rows == 0) return;
    Cursor c{buf, last_style_, last_w_};
    seek_bottom(c, anchor_ ? std::optional{std::pair{anchor_->line, anchor_->row}} : std::nullopt);

    if (rows > 0) {
        while (rows-- > 0 && c.up()) {}
        // Never past the top: a full screen must fit above the bottom row.
        Cursor top = c;
        int above = 0;
        while (above < last_h_ - 1 && top.up()) ++above;
        for (int need = last_h_ - 1 - above; need > 0 && c.down(); --need) {}
    } else {
        while (rows++ < 0 && c.down()) {}
    }
    if (c.at_end()) anchor_.reset();
    else anchor_ = Anchor{buf[c.li].id, c.ri};
}

void ChatView::to_top(const ChatBuffer& buf) {
    if (buf.empty()) return;
    anchor_ = Anchor{buf[0].id, 0};
    scroll(buf, 1);                      // clamps so the top fills the screen
}

bool ChatView::reaches_top(const ChatBuffer& buf) const {
    if (buf.empty() || last_h_ <= 0) return false;
    Cursor c{buf, last_style_, last_w_};
    seek_bottom(c, anchor_ ? std::optional{std::pair{anchor_->line, anchor_->row}} : std::nullopt);
    for (int i = 0; i < last_h_ - 1; ++i) if (!c.up()) return true;
    return c.li == 0;
}

std::size_t ChatView::lines_below(const ChatBuffer& buf) const noexcept {
    if (!anchor_) return 0;
    if (auto idx = buf.index_of(anchor_->line)) return buf.size() - 1 - *idx;
    return buf.size();
}

maya::Element ChatView::element(const ChatBuffer& buf, const ChatStyle& st) const {
    return maya::dsl::fill([this, &buf, st](int w, int h) {
        return stack_rows(rows(buf, st, w, h));
    }).build();
}

}  // namespace nx::tui
