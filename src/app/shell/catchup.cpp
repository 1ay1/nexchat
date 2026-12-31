// SPDX-License-Identifier: MIT
// /catchup: what was said in every tab since it was last looked at, the short
// of it, in a tab of its own.
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <utility>

#include "shell.hpp"

namespace nx::app {
namespace {

using client::Tab;
using Unread = Shell::ShownTab::Unread;

constexpr std::size_t few = 5;          ///< that many aren't worth making short
constexpr std::size_t most_to_you = 40, most_picks = 8, most_talkers = 5, most_words = 6;

std::time_t seconds(client::Time t) { return std::chrono::system_clock::to_time_t(t); }
std::string lower(std::string_view s) { return irc::fold(s, irc::CaseMapping::ascii); }
std::string count(std::size_t n, const std::string& what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }
std::string people(std::size_t n) { return n == 1 ? "1 person" : std::to_string(n) + " people"; }

void title(Tab to, const std::string& text, client::Time at) { nx_ui_print(key_of(to), ("\x03" "22" + text + "\x0f").c_str(), seconds(at), 0); }
void note(Tab to, const std::string& text, client::Time at) { nx_ui_print(key_of(to), ("\x03" "24*\x0f\t" + text).c_str(), seconds(at), 0); }

/// As it was said; `where`: the tab, when that isn't clear from what's above it.
void quote(Tab to, const Unread& u, const std::string& where, const std::string& after = {}) {
    const auto nick = "\x03" + std::to_string(nick_colour(u.who)) + u.who + "\x0f";
    const auto cut = client::cut(u.text, 300);
    std::string text = cut.empty() ? "" : std::string{cut.front()};
    if (text.size() < u.text.size()) text += "\xe2\x80\xa6";
    nx_ui_print(key_of(to), ((u.action ? "*\t" : nick + "\t") + (where.empty() ? "" : "\x03" "14" + where + "\x0f ") + (u.action ? nick + " " : "") + text +
                             (after.empty() ? "" : "  \x03" "14" + after + "\x0f")).c_str(), seconds(u.at), 0);
}

bool has_link(std::string_view text) {
    for (auto word = client::next_word(text); !word.empty(); word = client::next_word(text))
        if (word_type({}, word) == 1) return true;
    return false;
}

/// Said all the time, whatever it's about. Only those of four letters and more.
constexpr std::array usual = std::to_array<std::string_view>({
    "about", "actually", "after", "again", "also", "always", "another", "anyone", "anything", "aren't", "back", "because", "been", "before",
    "being", "better", "both", "came", "can't", "come", "could", "couldn't", "didn't", "does", "doesn't", "doing", "don't", "done", "down",
    "each", "else", "even", "ever", "every", "everyone", "everything", "from", "gets", "getting", "give", "goes", "going", "gone", "good",
    "guess", "haha", "hasn't", "have", "haven't", "having", "hello", "here", "into", "isn't", "it's", "just", "keep", "kind", "know", "last",
    "least", "less", "like", "little", "long", "look", "looks", "made", "make", "makes", "many", "maybe", "mean", "might", "more", "most",
    "much", "must", "need", "never", "nice", "nope", "nothing", "okay", "once", "only", "other", "over", "people", "pretty", "probably",
    "really", "right", "said", "same", "seems", "should", "since", "some", "someone", "something", "still", "such", "sure", "take", "than",
    "thank", "thanks", "that", "that's", "their", "them", "then", "there", "there's", "these", "they", "they're", "thing", "things", "think",
    "this", "those", "though", "through", "time", "today", "tried", "trying", "under", "until", "used", "using", "very", "want", "wasn't",
    "well", "were", "what", "what's", "when", "where", "which", "while", "will", "with", "without", "won't", "work", "works", "would",
    "yeah", "year", "yes", "you're", "your",
});
static_assert(std::ranges::is_sorted(usual));

/// The words several people came back to.
std::string words_of(const std::vector<const Unread*>& said) {
    struct Word { std::size_t times = 0; std::set<std::string> by; };
    std::map<std::string, Word> words;
    std::set<std::string> nicks;
    for (const auto* u : said) nicks.insert(lower(u->who));
    for (const auto* u : said) {
        if (u->bot) continue;
        std::string_view rest = u->text;
        for (auto word = client::next_word(rest); !word.empty(); word = client::next_word(rest)) {
            if (word_type({}, word) == 1) continue;
            constexpr std::string_view edges = ".,:;!?()[]{}<>\"'`*_~";
            const auto from = word.find_first_not_of(edges);
            if (from == word.npos) continue;
            const auto key = lower(word.substr(from, word.find_last_not_of(edges) - from + 1));
            const bool letters = std::ranges::any_of(key, [](char c) { return (c >= 'a' && c <= 'z') || static_cast<unsigned char>(c) >= 0x80; });
            if (key.size() < 4 || key.size() > 40 || !letters || nicks.contains(key) || std::ranges::binary_search(usual, std::string_view{key})) continue;
            auto& w = words[key];
            ++w.times, w.by.insert(lower(u->who));
        }
    }
    std::vector<std::pair<std::string, Word>> best;
    for (auto& w : words)
        if (w.second.times >= 3 && w.second.by.size() >= 2) best.push_back(w);
    std::ranges::stable_sort(best, std::greater{}, [](const auto& w) { return std::pair{w.second.by.size(), w.second.times}; });
    std::string out;
    for (std::size_t i = 0; i < std::min(best.size(), most_words); ++i) out += (i ? ", " : "") + best[i].first;
    return out;
}

/// Who said most, and how much.
std::string talkers_of(const std::vector<const Unread*>& said, std::size_t& all) {
    std::map<std::string, std::pair<std::string, std::size_t>> by;
    for (const auto* u : said) by.try_emplace(lower(u->who), u->who, 0).first->second.second++;
    std::vector<std::pair<std::string, std::size_t>> best;
    for (auto& [key, one] : by) best.push_back(one);
    std::ranges::stable_sort(best, std::greater{}, &std::pair<std::string, std::size_t>::second);
    all = best.size();
    std::string out;
    for (std::size_t i = 0; i < std::min(all, most_talkers); ++i) out += (i ? ", " : "") + best[i].first + " (" + std::to_string(best[i].second) + ")";
    return all > most_talkers ? out + " and " + std::to_string(all - most_talkers) + " more" : out;
}

/// "👍 3  🎉", or "".
std::string reactions_to(const Shell::ShownTab& shown, const Unread& u, std::size_t& all) {
    all = 0;
    const auto it = u.msgid.empty() ? shown.reactions.end() : shown.reactions.find(u.msgid);
    if (it == shown.reactions.end()) return {};
    std::map<std::string, std::size_t> by;
    for (const auto& [emoji, who] : it->second) ++by[emoji], ++all;
    std::string out;
    for (const auto& [emoji, n] : by) out += (out.empty() ? "" : "  ") + emoji + (n > 1 ? " " + std::to_string(n) : "");
    return out;
}

void one_tab(Tab to, const Shell::ShownTab& shown, const std::string& name) {
    std::vector<const Unread*> said;
    for (const auto& u : shown.unread)
        if (!u.to_you) said.push_back(&u);
    if (said.empty()) return;
    std::size_t who = 0;
    const auto talkers = talkers_of(said, who);
    title(to, name + ": " + count(said.size(), "message") + " from " + people(who), said.front()->at);
    std::size_t liked = 0;
    if (said.size() <= few) {
        for (const auto* u : said) {
            const auto reactions = reactions_to(shown, *u, liked);
            quote(to, *u, "", reactions);
        }
        return;
    }
    note(to, "Talking: " + talkers, said.back()->at);
    if (const auto words = words_of(said); !words.empty()) note(to, "About: " + words, said.back()->at);
    // what people reacted to, and links: the ones with most to them, in their order
    struct Pick { const Unread* what; std::size_t worth; std::string reactions; };
    std::vector<Pick> picks;
    for (const auto* u : said) {
        auto reactions = reactions_to(shown, *u, liked);
        const auto worth = 2 * liked + (!u->bot && has_link(u->text) ? 1 : 0);
        if (worth) picks.push_back({u, worth, std::move(reactions)});
    }
    std::ranges::stable_sort(picks, std::greater{}, &Pick::worth);
    if (picks.size() > most_picks) picks.resize(most_picks);
    std::ranges::stable_sort(picks, {}, [](const Pick& p) { return p.what->at; });
    for (const auto& p : picks) quote(to, *p.what, "", p.reactions);
}

}  // namespace

void Shell::ShownTab::forget(const std::function<bool(const Unread&)>& which) {
    std::size_t at = 0, seen = looked;
    std::erase_if(unread, [&](const Unread& u) {
        const bool goes = which(u);
        if (at++ < looked && goes) --seen;
        return goes;
    });
    looked = seen;
}

void looked_at(std::optional<Tab> now) {
    auto& s = shell();
    const auto opened = std::exchange(s.opened, {});
    if (!now) return;
    if (const auto it = s.tabs.find(*now); it != s.tabs.end()) {
        auto& t = it->second;
        // what came to it on the screen isn't unread; what was there when they came to it still is
        if (now == s.front) t.unread.resize(std::min(t.unread.size(), t.looked));
        else if (opened.contains(*now)) t.unread.clear();
        t.looked = t.unread.size();
    }
    if (is_results(*now) || now == s.reading) return;   // /catchup's own tab is still about the one before
    if (const auto it = s.reading ? s.tabs.find(*s.reading) : s.tabs.end(); it != s.tabs.end()) {
        auto& t = it->second;
        t.unread.erase(t.unread.begin(), t.unread.begin() + static_cast<std::ptrdiff_t>(std::exchange(t.looked, 0)));
    }
    s.reading = now;
}

void catch_up(Tab tab) {
    auto& s = shell();
    const Tab to{tab.net, catchup_buffer};
    struct One { const Shell::ShownTab* shown; std::string name; };
    std::vector<One> tabs;
    std::vector<std::pair<const Unread*, std::string>> to_you;
    std::set<client::NetId> nets;
    std::set<std::string> who;
    std::size_t all = 0;
    for (const auto& [t, shown] : s.tabs) if (!shown.unread.empty()) nets.insert(t.net);
    for (const auto& [t, shown] : s.tabs) {
        if (shown.unread.empty()) continue;
        const auto network = network_name(t.net);
        tabs.push_back({&shown, nets.size() > 1 && t.buffer != client::BufferId::server ? network + " / " + shown.name : shown.name});
        const auto* b = s.buffer(t);
        const bool query = b && b->kind == client::Buffer::Kind::query;
        for (const auto& u : shown.unread) {
            who.insert(lower(u.who)), ++all;
            if (u.to_you) to_you.emplace_back(&u, query ? "private" : tabs.back().name);
        }
    }
    if (!all) return note(s.front == to ? to : tab, "Nothing new: you've seen it all.", client::wall_clock());

    s.searched = tab;
    results_tab(to, "(catchup)");
    title(to, "While you were elsewhere: " + count(all, "message") + " from " + people(who.size()) + " in " + count(tabs.size(), "tab"), client::wall_clock());
    if (!to_you.empty()) {
        std::ranges::stable_sort(to_you, {}, [](const auto& u) { return u.first->at; });
        title(to, "To you: " + std::to_string(to_you.size()), to_you.front().first->at);
        const auto skip = to_you.size() - std::min(to_you.size(), most_to_you);
        if (skip) note(to, std::to_string(skip) + " more before these", to_you[skip].first->at);
        for (std::size_t i = skip; i < to_you.size(); ++i) quote(to, *to_you[i].first, to_you[i].second);
    }
    std::ranges::stable_sort(tabs, std::greater{}, [](const One& o) { return o.shown->unread.size(); });
    for (const auto& o : tabs) one_tab(to, *o.shown, o.name);
}

}  // namespace nx::app
