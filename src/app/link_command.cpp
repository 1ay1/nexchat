// SPDX-License-Identifier: MIT
#include "link_command.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "../irc/isupport.hpp"

namespace nx::app {
namespace {

using Words = std::vector<std::string>;

bool begins(std::string_view text, std::string_view with) {
    return text.size() > with.size() && irc::same_name(text.substr(0, with.size()), with, irc::CaseMapping::ascii);
}

/// The link as a program gets it; "" if it's none to give away.
std::string safe_link(std::string_view url) {
    if (std::ranges::any_of(url, [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '\x7f'; })) return {};
    if (begins(url, "www.")) return "https://" + std::string{url};
    for (const std::string_view scheme : {"http://", "https://", "irc://", "ircs://", "ftp://", "ftps://", "mailto:"})
        if (begins(url, scheme)) return std::string{url};
    return {};
}

std::expected<Words, std::string> split(std::string_view command) {
    Words words;
    bool in_word = false;
    char quote = 0;
    for (std::size_t i = 0; i < command.size(); ++i) {
        const char c = command[i];
        if (!quote && (c == ' ' || c == '\t')) {
            in_word = false;
            continue;
        }
        if (!std::exchange(in_word, true)) words.emplace_back();
#ifndef _WIN32   // where it's what folders are parted with
        if (c == '\\' && quote != '\'' && i + 1 < command.size()) {
            words.back() += command[++i];
            continue;
        }
#endif
        if (quote ? c == quote : c == '"' || c == '\'') quote = quote ? '\0' : c;
        else words.back() += c;
    }
    if (quote) return std::unexpected("a quote in it isn't closed");
    return words;
}

/// "sh -c '... %s'", "xterm -e 'lynx %s'": the link would be read as commands.
/// Windows' shells read all of their arguments so.
bool feeds_a_shell(const Words& words) {
    const auto any = [](std::string_view name, std::initializer_list<std::string_view> of) {
        return std::ranges::any_of(of, [&](auto s) { return irc::same_name(name, s, irc::CaseMapping::ascii); });
    };
    bool shell = false;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i].contains("%s") && words[i].find_first_of(" \t;|$`") != std::string::npos) return true;
        const auto name = std::string_view{words[i]}.substr(words[i].find_last_of("/\\") + 1);
        if (any(name, {"cmd", "cmd.exe", "powershell", "powershell.exe", "pwsh", "pwsh.exe"})) return true;
        shell |= any(name, {"sh", "bash", "dash", "zsh", "ksh", "fish"});
        const bool option = i > 0 && words[i - 1].starts_with('-') && words[i - 1].contains('c');
        if (shell && option && words[i].contains("%s")) return true;
    }
    return false;
}

}  // namespace

std::expected<Words, std::string> link_command(std::string_view command, std::string_view url) {
    const auto link = safe_link(url);
    if (link.empty()) return std::unexpected("Only web, IRC, FTP and mail links are given to a program.");
    if (command.starts_with('!')) command.remove_prefix(1);   // how older files mark a program
    auto words = split(command);
    if (!words) return std::unexpected("The command for this link can't be run: " + words.error() + ".");
    if (words->empty() || words->front().empty()) return std::unexpected("There's no command for this. Settings > URL Handlers has them.");
    if (words->front().contains("%s")) return std::unexpected("A link can't be the program to run.");
    if (feeds_a_shell(*words)) return std::unexpected("The link would be read as shell commands. Write it as: sh -c 'program \"$1\"' sh %s");

    bool there = false;
    for (auto& word : *words)
        for (std::size_t at = 0; (at = word.find("%s", at)) != word.npos; at += link.size()) {
            word.replace(at, 2, link);
            there = true;
        }
    if (!there) words->push_back(link);
    return words;
}

}  // namespace nx::app
