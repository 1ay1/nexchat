// SPDX-License-Identifier: MIT
#include "text_events.hpp"

#include <algorithm>

#include "../client/text.hpp"

namespace nx::app {
namespace {

bool digit(char c) { return c >= '0' && c <= '9'; }

char code_of(char letter) {
    switch (letter) {
        case 'B': return '\x02';
        case 'C': return '\x03';
        case 'O': return '\x0f';
        case 'R': return '\x16';
        case 'H': return '\x08';   // hidden, but copied
        case 'I': return '\x1d';
        case 'S': return '\x1e';
        case 'U': return '\x1f';
        default: return 0;
    }
}

}  // namespace

std::string with_codes(std::string_view line) {
    std::string out;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] != '%' || i + 1 == line.size()) {
            out += line[i];
        } else if (const char code = code_of(line[++i])) {
            out += code;
        } else {
            if (line[i] != '%') out += '%';
            out += line[i];
        }
    }
    return out;
}

TextEvents::TextEvents() {
    for (const auto& e : text_events) written_.emplace_back(e.line), lines_.push_back(with_codes(e.line));
}

bool TextEvents::set(int event, std::string_view line) {
    const auto at = static_cast<std::size_t>(event);
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] != '%' && line[i] != '$') continue;
        const bool code = line[i] == '%';
        if (++i == line.size()) return false;
        const char c = line[i];
        if (code) {
            if (c != '%' && !code_of(c)) return false;
        } else if (c == 'a') {
            if (i + 3 >= line.size() || !digit(line[i + 1]) || !digit(line[i + 2]) || !digit(line[i + 3])) return false;
            i += 3;
        } else if (c != 't' && !(c >= '1' && c <= '0' + text_events[at].args)) {
            return false;
        }
    }
    written_[at] = line;
    std::ranges::replace_if(written_[at], [](char c) { return c == '\n' || c == '\r'; }, ' ');
    lines_[at] = with_codes(written_[at]);
    return true;
}

std::string TextEvents::conf() const {
    std::string out;
    for (std::size_t i = 0; i < written_.size(); ++i)
        if (written_[i] != text_events[i].line)
            out.append("event_name=").append(text_events[i].name).append("\nevent_text=").append(written_[i]).append("\n\n");
    return out;
}

void TextEvents::load(std::string_view conf) {
    std::size_t at = lines_.size();
    while (!conf.empty()) {
        auto line = client::next_item(conf, '\n');
        if (line.ends_with('\r')) line.remove_suffix(1);
        const auto eq = line.find('=');
        if (eq == line.npos) continue;
        auto key = line.substr(0, eq), value = line.substr(eq + 1);
        while (key.ends_with(' ')) key.remove_suffix(1);
        while (value.starts_with(' ')) value.remove_prefix(1);
        if (key == "event_name") {
            for (at = 0; at < lines_.size() && text_events[at].name != value;) ++at;
        } else if (key == "event_text" && at < lines_.size()) {
            written_[at] = value;
            lines_[at] = with_codes(value);
        }
    }
}

/// What turns text around (U+202A to 202E, 2066 to 2069) ends with the name or
/// the message it's in: a nick can't make the rest of the line read backwards.
static std::string isolated(const std::string& s) {
    const auto turns = [&](std::size_t i) {
        if (i + 2 >= s.size() || s[i] != '\xe2') return 0;
        const auto a = static_cast<unsigned char>(s[i + 1]), b = static_cast<unsigned char>(s[i + 2]);
        return a == 0x80 && b >= 0xaa && b <= 0xae ? 1 : a == 0x81 && b >= 0xa6 && b <= 0xa9 ? 2 : 0;
    };
    std::string out;
    bool any = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const int kind = turns(i);
        any |= kind != 0;
        if (kind == 2) i += 2;   // an isolate's end would be the end of ours
        else out += s[i];
    }
    return any ? "\xe2\x81\xa8" + out + "\xe2\x81\xa9" : s;
}

std::string TextEvents::text(int event, std::span<const std::string> args) const {
    const std::string_view line = lines_[static_cast<std::size_t>(event)];
    std::string out;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] != '$' || i + 1 == line.size()) {
            out += line[i];
        } else if (const char c = line[++i]; c == 't') {
            out += '\t';
        } else if (c == 'a' && i + 3 < line.size() && digit(line[i + 1]) && digit(line[i + 2]) && digit(line[i + 3])) {
            // $a and a byte, in three digits
            const int byte = (line[i + 1] - '0') * 100 + (line[i + 2] - '0') * 10 + line[i + 3] - '0';
            if (byte > 0 && byte < 256) out += static_cast<char>(byte);
            i += 3;
        } else if (c >= '1' && c <= '9') {
            if (const auto n = static_cast<std::size_t>(c - '1'); n < args.size()) out += isolated(args[n]);
        } else {
            out += '$';
            out += c;
        }
    }
    return out;
}

}  // namespace nx::app
