// SPDX-License-Identifier: MIT
#pragma once
// nx::dcc::Transfers — every file and direct chat there is, on all networks.
//
// Like client::Hub it does nothing by itself: a program gives it the requests
// that come (request()), what the person wants (command(), accept()…) and what
// the wires say (on_wire()), keeps wires() up (stream.hpp), and does what
// take_outs() has, in that order.

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "../client/hub.hpp"
#include "request.hpp"
#include "wire.hpp"

namespace nx::dcc {

using client::NetId, client::Tab;

struct Options {
    enum class Offers : std::uint8_t { listed, ask, save } offers = Offers::ask;
    bool          auto_chat = false, auto_resume = true;
    bool          forget_ended = false;            ///< off the list by themselves
    bool          nick_in_name = false, fill_spaces = false, fast_send = true;
    std::string   folder, done_folder;
    std::uint16_t port_first = 0, port_last = 0;
    std::uint64_t max_send = 0, max_get = 0, all_send = 0, all_get = 0;   ///< bytes a second; 0: no limit
    std::size_t   block = 1024;
    int           permissions = 0600;
    std::chrono::seconds timeout{180}, stall{60};
    net::Proxy    proxy;
};

struct Item {
    enum class Kind : std::uint8_t { send, receive, chat };
    enum class State : std::uint8_t { waiting, active, failed, done, connecting, aborted };

    int           id = 0;
    Tab           tab;                             ///< where what becomes of it is told
    std::string   nick;
    Kind          kind = Kind::send;
    State         state = State::waiting;
    std::string   file;                            ///< its name here
    std::uint64_t size = 0, pos = 0, cps = 0;
    std::string   peer;                            ///< the address at the other end

    bool          theirs = false;                  ///< they offered it
    Request       request;                         ///< as it was offered
    std::uint64_t asked = 0;                       ///< to go on from here
    bool          up = false;                      ///< its wire should be
    WireOptions   wire;
    Control       control;

    [[nodiscard]] bool ended() const { return state == State::failed || state == State::done || state == State::aborted; }
};

// ── what to do about it ─────────────────────────────────────────────────

struct Send    { Tab tab; std::string nick, words; };          ///< a CTCP request to them
struct Tell    { Tab tab; std::string_view event; std::vector<std::string> args; };   ///< a text event, by its name
struct Say     { Tab tab; std::string text; };                 ///< nexchat's own words
struct Opened  { NetId net; std::string nick; };               ///< a chat: it has a tab, =nick
struct Spoken  { NetId net; std::string nick, text; bool own; };   ///< in it
struct Ask     { int id; std::string question; };              ///< accept() if it's yes
struct Choose  { Tab tab; std::string nick, command; };        ///< which files? Then `command` and each one
struct Listed  { Item::Kind kind; };                           ///< there's a new one
using Out = std::variant<Send, Tell, Say, Opened, Spoken, Ask, Choose, Listed>;

class Transfers {
public:
    struct Line { int id; WireOptions options; Control control; };

    void options(Options o);
    /// The address a network's server has; "" when it's not for us to know.
    void server(NetId net, std::string address) { servers_[net] = std::move(address); }
    /// Our own there, or a name for it: the one to tell others.
    void own_host(NetId net, std::string host) { own_[net] = std::move(host); }

    /// CTCP DCC from someone: what follows "DCC ".
    void request(Tab tab, const std::string& nick, std::string_view words);
    void on_wire(int id, WireEvent event);

    /// What follows /dcc. False: that's not how it's used.
    [[nodiscard]] bool command(Tab tab, std::string_view args);
    /// /send: passive by itself when nobody could reach us.
    [[nodiscard]] bool send(Tab tab, std::string_view args);
    /// Say it in a chat. False: there's no open one with them.
    [[nodiscard]] bool chat_line(NetId net, std::string_view nick, const std::string& text);
    /// Tell the person something, in its place among the rest.
    void say(Tab tab, std::string text) { outs_.push_back(Say{tab, std::move(text)}); }
    void accept(int id, bool resume = false);
    void abort(int id);
    void abort_chat(NetId net, std::string_view nick);
    /// They have another name now. An open chat keeps the one it began with, as its tab does.
    void renamed(NetId net, std::string_view from, const std::string& to);
    void clear();                                  ///< those that ended

    [[nodiscard]] const std::vector<Item>& items() const noexcept { return items_; }
    [[nodiscard]] std::vector<Line> lines() const; ///< that should be up
    [[nodiscard]] std::vector<Out>  take_outs() { return std::exchange(outs_, {}); }
    [[nodiscard]] bool take_changed() { return std::exchange(changed_, false); }

private:
    using Kind = Item::Kind;
    using State = Item::State;
    using Reach = WireOptions::Reach;

    void tell(Tab tab, std::string_view event, std::vector<std::string> args) { outs_.push_back(Tell{tab, event, std::move(args)}); }
    [[nodiscard]] Item* find(int id);
    template <class F> [[nodiscard]] Item* find(NetId net, std::string_view nick, Kind kind, F&& also);
    Item& add(Tab tab, std::string_view nick, Kind kind);
    void  start(Item& i, Reach reach);
    void  offered(Tab tab, const std::string& nick, Request r);
    [[nodiscard]] bool answered(Tab tab, const std::string& nick, const Request& r);
    [[nodiscard]] bool send_files(Tab tab, std::string_view args, Reach reach, std::string_view command);
    [[nodiscard]] bool chat(Tab tab, std::string_view nick, Reach reach);
    void  list(Tab tab);
    void  close(Tab tab, Kind kind, std::string_view nick, std::string_view file);
    void  ready(Item& i, const Ready& r);
    void  failed(Item& i, const Failed& f);
    void  end(Item& i, State state);

    Options                      options_;
    Throttle                     all_send_, all_get_;
    std::map<NetId, std::string> servers_, own_;
    std::vector<Item>            items_;           ///< oldest first
    std::vector<Out>             outs_;
    int                          last_id_ = 0;
    bool                         changed_ = false;
};

}  // namespace nx::dcc
