// SPDX-License-Identifier: MIT
#include "logs.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace nx::app {
namespace {

namespace fs = std::filesystem;
using client::Time;

long seconds(Time t) { return static_cast<long>(std::chrono::floor<std::chrono::seconds>(t).time_since_epoch().count()); }

/// "T 1798424477 text"
bool parse(std::string_view line, Old& out) {
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (!line.starts_with("T ")) return false;
    line.remove_prefix(2);
    const auto space = line.find(' ');
    if (space == line.npos) return false;
    out.at = client::parse_unix(line.substr(0, space));
    out.text = line.substr(space + 1);
    return out.at != Time{};
}

std::string one_line(std::string_view text) {
    std::string out{text};
    std::ranges::replace_if(out, [](char c) { return c == '\n' || c == '\r'; }, ' ');
    return out;
}

}  // namespace

std::string file_name(std::string_view name) {
    std::string out = irc::fold(name, irc::CaseMapping::rfc1459);
    for (char& c : out) {
        const bool bad = c == '/' || (c >= 0 && c < ' ') || c == 0x7f
#ifdef _WIN32
                         || std::string_view{"\\<>:\"|?*"}.contains(c)
#endif
            ;
        if (bad) c = '_';
    }
    if (out.empty() || out.front() == '.') out.insert(0, 1, '_');   // never "..", and never hidden
#ifdef _WIN32
    // devices, whatever comes after the dot
    const auto stem = out.substr(0, out.find('.'));
    const bool numbered = stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9';
    if (numbered || stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") out.insert(0, 1, '_');
#endif
    return std::string{client::cut(out, 200).front()};
}

std::string scrollback_path(std::string_view network, std::string_view tab) {
    return "scrollback/" + file_name(network) + "/" + file_name(tab) + ".txt";
}

std::string log_path(std::string_view mask, std::string_view network, std::string_view server, std::string_view tab, Time now) {
    std::string format;
    const auto put = [&](std::string_view name) {
        for (const char c : file_name(name)) format += c == '%' ? "%%" : std::string(1, c);
    };
    for (std::size_t i = 0; i < mask.size(); ++i) {
        const char next = mask[i] == '%' && i + 1 < mask.size() ? mask[i + 1] : '\0';
        if (next) ++i;
        if (next == 'n') put(network);
        else if (next == 'c') put(tab);
        else if (next == 's') put(server);
        else if (next) format += '%', format += next;
        else format += mask[i] == '%' ? "%%" : std::string(1, mask[i]);
    }
    const auto path = time_text(format, now);
    return fs::path{path}.is_absolute() ? path : "logs/" + path;
}

std::string scrollback_line(const Shown& s) { return "T " + std::to_string(seconds(s.at)) + " " + one_line(s.text) + "\n"; }

std::string log_line(const Shown& s, const Prefs& prefs) {
    return (prefs.on("stamp_log") ? time_text(prefs.text("stamp_log_format"), s.at) : "") + one_line(client::plain_text(s.text)) + "\n";
}

std::string time_text(const std::string& format, Time t) {
    if (format.empty()) return {};
    const auto when = std::chrono::system_clock::to_time_t(t);
    std::tm here{};
#ifdef _WIN32
    localtime_s(&here, &when);
#else
    localtime_r(&when, &here);
#endif
    char text[1024];
    return {text, std::strftime(text, sizeof text, format.c_str(), &here)};
}

std::string append(const std::string& path, std::string_view text) {
    std::error_code ec;
    fs::create_directories(fs::path{path}.parent_path(), ec);
    std::ofstream out{path, std::ios::binary | std::ios::app};
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    return out ? "" : "can't write " + path;
}

std::vector<Old> recall(const std::string& path, std::size_t most) {
    std::vector<Old> out;
    const auto text = store::read_file(path);
    if (!text) return out;
    for (std::string_view rest = *text; !rest.empty();)
        if (Old line; parse(client::next_item(rest, '\n'), line)) out.push_back(std::move(line));
    if (out.size() > most) {
        out.erase(out.begin(), out.end() - static_cast<std::ptrdiff_t>(most));
        std::string kept;
        for (const auto& line : out) kept += scrollback_line({{}, line.at, line.text});
        (void)store::write_file(path, kept);
    }
    return out;
}

client::ByName<Time> last_lines(const std::string& dir) {
    client::ByName<Time> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it{fs::path{dir} / "scrollback", ec}, end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".txt") continue;
        std::ifstream in{it->path(), std::ios::binary | std::ios::ate};
        const auto size = static_cast<std::streamoff>(in.tellg());
        constexpr std::streamoff enough = 8192;
        in.seekg(std::max<std::streamoff>(0, size - enough));
        std::string tail(static_cast<std::size_t>(std::clamp<std::streamoff>(size, 0, enough)), '\0');
        in.read(tail.data(), static_cast<std::streamsize>(tail.size()));
        Time last{};
        for (std::string_view rest = tail; !rest.empty();)
            if (Old line; parse(client::next_item(rest, '\n'), line)) last = std::max(last, line.at);
        if (last != Time{}) out[it->path().lexically_relative(dir).generic_string()] = last;
    }
    return out;
}

}  // namespace nx::app
