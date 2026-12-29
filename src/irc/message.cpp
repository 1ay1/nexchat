// SPDX-License-Identifier: MIT
#include "message.hpp"

#include <algorithm>

namespace nx::irc {
namespace {

constexpr bool digit(char c) noexcept { return c >= '0' && c <= '9'; }
constexpr bool letter(char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
constexpr char upper(char c) noexcept { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; }

bool is_numeric(std::string_view s) noexcept { return s.size() == 3 && std::ranges::all_of(s, digit); }
bool is_command(std::string_view s) noexcept {
    return is_numeric(s) || (!s.empty() && std::ranges::all_of(s, letter));
}

void skip_spaces(std::string_view& s) noexcept {
    s.remove_prefix(std::min(s.find_first_not_of(' '), s.size()));
}
std::string_view take_word(std::string_view& s) noexcept {
    const auto word = s.substr(0, s.find(' '));
    s.remove_prefix(word.size());
    skip_spaces(s);
    return word;
}

}  // namespace

Source Source::parse(std::string_view s) noexcept {
    Source out;
    if (const auto at = s.find('@'); at != s.npos) {
        out.host = s.substr(at + 1);
        s = s.substr(0, at);
    }
    if (const auto bang = s.find('!'); bang != s.npos) {
        out.user = s.substr(bang + 1);
        s = s.substr(0, bang);
    }
    out.nick = s;
    return out;
}

std::optional<std::string_view> Tags::find(std::string_view key) const noexcept {
    std::optional<std::string_view> found;
    for (std::string_view rest = raw_; !rest.empty();) {
        const auto tag = rest.substr(0, rest.find(';'));
        rest.remove_prefix(std::min(tag.size() + 1, rest.size()));
        const auto eq = tag.find('=');
        if (tag.substr(0, eq) == key)   // sent twice: the last one counts
            found = eq == tag.npos ? std::string_view{} : tag.substr(eq + 1);
    }
    return found;
}

std::optional<std::string> Tags::get(std::string_view key) const {
    return find(key).transform(unescape_tag);
}

std::string unescape_tag(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\') {
            out += v[i];
            continue;
        }
        if (++i == v.size()) break;   // a lone backslash at the end is dropped
        switch (v[i]) {
            case ':': out += ';'; break;
            case 's': out += ' '; break;
            case 'r': out += '\r'; break;
            case 'n': out += '\n'; break;
            default:  out += v[i]; break;
        }
    }
    return out;
}

std::string escape_tag(std::string_view v) {
    std::string out;
    out.reserve(v.size());
    for (const char c : v) {
        switch (c) {
            case ';':  out += "\\:"; break;
            case ' ':  out += "\\s"; break;
            case '\\': out += "\\\\"; break;
            case '\r': out += "\\r"; break;
            case '\n': out += "\\n"; break;
            default:   out += c; break;
        }
    }
    return out;
}

bool Message::is(std::string_view name) const noexcept {
    return std::ranges::equal(command, name, {}, upper, upper);
}

std::expected<Message, ParseError> parse(std::string_view line) noexcept {
    while (line.ends_with('\n') || line.ends_with('\r')) line.remove_suffix(1);
    skip_spaces(line);
    if (line.empty()) return std::unexpected(ParseError::empty);

    Message m;
    if (line.starts_with('@')) m.tags = Tags(take_word(line).substr(1));
    if (line.starts_with(':')) m.source = Source::parse(take_word(line).substr(1));

    m.command = take_word(line);
    if (m.command.empty()) return std::unexpected(ParseError::no_command);
    if (!is_command(m.command)) return std::unexpected(ParseError::bad_command);
    if (is_numeric(m.command))
        m.numeric = (m.command[0] - '0') * 100 + (m.command[1] - '0') * 10 + (m.command[2] - '0');

    while (!line.empty()) {
        const bool colon = line.starts_with(':');
        // the fifteenth is the rest of the line, with or without its colon
        if (colon || m.count_ + 1 == Message::max_params) {
            m.params_[m.count_++] = line.substr(colon);
            break;
        }
        m.params_[m.count_++] = take_word(line);
    }
    return m;
}

std::string_view describe(ComposeError e) noexcept {
    switch (e) {
        case ComposeError::bad_command:  return "malformed command";
        case ComposeError::control_char: return "line break in a parameter";
        case ComposeError::bad_middle:   return "space in a parameter";
        case ComposeError::too_many:     return "too many parameters";
        case ComposeError::too_long:     return "line too long";
    }
    return "?";
}

/// Which parameter is text for people. It always gets its ':', needed or not:
/// that's what everyone sends, and what a careless bot or bridge looks for.
constexpr std::pair<std::string_view, std::size_t> texts[] = {
    {"PRIVMSG", 1}, {"NOTICE", 1}, {"TOPIC", 1}, {"PART", 1}, {"QUIT", 0}, {"KICK", 2}, {"AWAY", 0}, {"REDACT", 2},
    {"METADATA", 3}};

std::expected<std::string, ComposeError>
compose(std::string_view command, std::span<const std::string_view> params) {
    using namespace std::string_view_literals;
    if (!is_command(command)) return std::unexpected(ComposeError::bad_command);
    if (params.size() > Message::max_params) return std::unexpected(ComposeError::too_many);
    const auto* text = std::ranges::find(texts, command, &std::pair<std::string_view, std::size_t>::first);

    std::string out{command};
    for (std::size_t i = 0; i < params.size(); ++i) {
        const auto p = params[i];
        if (p.find_first_of("\r\n\0"sv) != p.npos) return std::unexpected(ComposeError::control_char);
        const bool needs_colon = p.empty() || p.starts_with(':') || p.contains(' ');
        if (needs_colon && i + 1 < params.size()) return std::unexpected(ComposeError::bad_middle);
        const bool is_text = text != std::end(texts) && i == text->second && i + 1 == params.size();
        out += needs_colon || is_text ? " :" : " ";
        out += p;
    }
    if (out.size() > 510) return std::unexpected(ComposeError::too_long);
    return out;
}

}  // namespace nx::irc
