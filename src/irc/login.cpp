// SPDX-License-Identifier: MIT
#include "login.hpp"

#include <algorithm>
#include <charconv>
#include <utility>

namespace nx::irc {
namespace {

constexpr std::size_t sasl_piece = 400;
constexpr std::size_t sasl_limit = 16 * 1024;   // no real challenge comes near

std::string_view take(std::string_view& rest, char separator) {
    const auto item = rest.substr(0, rest.find(separator));
    rest.remove_prefix(std::min(item.size() + 1, rest.size()));
    return item;
}

bool lists(std::string_view all, std::string_view one) {
    while (!all.empty())
        if (take(all, ',') == one) return true;
    return false;
}

template <class T> std::optional<T> to_number(std::string_view s) {
    T n{};
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return n;
}

}  // namespace

Login::Login(LoginConfig config) : cfg_(std::move(config)) {}

void Login::send(std::string_view command, std::initializer_list<std::string_view> params) {
    if (phase_ == Phase::over) return;
    if (auto line = compose(command, params)) step_.send.push_back(std::move(*line));
    else refuse(std::string{command} + ": " + std::string{describe(line.error())});
}

void Login::refuse(std::string why) {
    if (phase_ == Phase::over) return;
    phase_ = Phase::over;
    step_.events.push_back(event::Refused{std::move(why)});
}

LoginStep Login::start() {
    if (cfg_.nicks.empty()) {
        refuse("no nick to use");
        return std::exchange(step_, {});
    }
    phase_ = Phase::registering;
    nick_ = cfg_.nicks.front();
    nicks_tried_ = 1;
    send("CAP", {"LS", "302"});
    if (!cfg_.server_password.empty()) send("PASS", {cfg_.server_password});
    send("NICK", {nick_});
    send("USER", {cfg_.user, "0", "*", cfg_.realname});
    return std::exchange(step_, {});
}

LoginStep Login::on(const Message& m) {
    if (phase_ == Phase::idle || phase_ == Phase::over) return {};
    const bool registering = phase_ == Phase::registering;

    if (m.is("CAP")) on_cap(m);
    else if (m.is("AUTHENTICATE")) on_authenticate(m.param(0));
    else if (registering && m.is("PING")) send("PONG", {m.last()});
    else if (registering && m.is("ERROR")) refuse(std::string{m.last()});
    else switch (m.numeric) {
        case 1:
            if (!registering) break;
            if (cfg_.sasl_required && !logged_in_) {
                refuse("not logged in: the server has no SASL");
                break;
            }
            phase_ = Phase::online;
            cap_ended_ = true;
            nick_ = m.param(0);   // the server may have changed it
            step_.events.push_back(event::Welcome{nick_});
            break;
        case 432: if (registering) next_nick(false, m.last()); break;
        case 433: case 436: case 437: if (registering) next_nick(true, m.last()); break;
        case 464: case 465: if (registering) refuse(std::string{m.last()}); break;

        case 903: case 907:
            if (mech_ == Mech::none) break;
            // whoever can't prove it knows the password isn't our server
            if (is_scram(mech_) && !scram_->verified()) {
                refuse("the server didn't prove who it is (SCRAM)");
                break;
            }
            mech_ = Mech::none;
            logged_in_ = true;
            step_.events.push_back(event::LoggedIn{});
            settle();
            break;
        case 908: mechs_ = m.param(1); break;
        case 904:
            // it doesn't have this one, and said what it has: one more try,
            // unless it has already seen credentials
            if (mech_ != Mech::none && mechs_ && !answered_ && pick_mech() != mech_ && start_sasl()) break;
            [[fallthrough]];
        case 902: case 905: case 906: sasl_failed(std::string{m.last()}); break;
        default: break;
    }
    return std::exchange(step_, {});
}

// ── capabilities ────────────────────────────────────────────────────────

void Login::on_cap(const Message& m) {
    const auto sub = m.param(1);
    const bool more = m.param(2) == "*" && m.params().size() > 3;
    const auto list = m.last();

    if (sub == "LS") {
        offer(list);
        if (more || phase_ == Phase::over) return;
        request_offered();
    } else if (sub == "NEW") {
        offer(list);
        if (phase_ != Phase::over) request_offered();
    } else if (sub == "DEL") {
        withdraw(list);
    } else if (sub == "ACK" || sub == "NAK") {
        if (requests_.empty()) {   // turned on without our asking: then it's on
            for (auto rest = sub == "ACK" ? list : std::string_view{}; !rest.empty();)
                if (const auto cap = take(rest, ' '); std::ranges::contains(cfg_.caps, cap)) enabled_.emplace(cap);
            return;
        }
        auto& asked = requests_.front();
        if (sub == "ACK") {
            for (auto rest = list; !rest.empty();) {
                const auto cap = take(rest, ' ');
                if (std::erase(asked, cap)) enabled_.emplace(cap);
            }
            if (!asked.empty()) return;   // the rest is in the next line
            requests_.pop_front();
            step_.events.push_back(event::CapsChanged{});
        } else {
            // all or nothing: ask for each on its own, to lose only the bad one
            const auto refused = std::move(asked);
            requests_.pop_front();
            if (refused.size() > 1)
                for (const auto& cap : refused) requests_.push_back({cap});
            else offered_.erase(refused.front());
        }
        next_request();
    }
}

void Login::offer(std::string_view list) {
    while (!list.empty() && phase_ != Phase::over) {
        auto item = take(list, ' ');
        const auto name = take(item, '=');
        if (name.empty()) continue;
        if (name == "sts" && !sts(item)) return;
        if (offered_.size() < 1000 || offered_.contains(name)) offered_.insert_or_assign(std::string{name}, std::string{item});   // no server has as many
    }
}

void Login::withdraw(std::string_view list) {
    while (!list.empty()) {
        const auto name = take(list, ' ');
        if (const auto it = offered_.find(name); it != offered_.end()) offered_.erase(it);
        if (const auto it = enabled_.find(name); it != enabled_.end()) enabled_.erase(it);
    }
    step_.events.push_back(event::CapsChanged{});
}

bool Login::sts(std::string_view value) {
    std::optional<std::uint16_t> port;
    std::optional<std::uint64_t> duration;
    while (!value.empty()) {
        auto item = take(value, ',');
        const auto key = take(item, '=');
        if (key == "port") port = to_number<std::uint16_t>(item);
        else if (key == "duration") duration = to_number<std::uint64_t>(item);
    }
    if (!cfg_.tls) {
        // over clear text anyone could have sent the duration: only the port counts
        if (!port || *port == 0) return true;
        phase_ = Phase::over;
        step_.events.push_back(event::StsUpgrade{*port});
        return false;
    }
    if (duration && cfg_.tls_verified) step_.events.push_back(event::StsPolicy{*duration});
    return true;
}

void Login::request_offered() {
    std::vector<std::string> batch;
    std::size_t length = 0;
    const auto want = [&](const std::string& cap) {
        if (!offered_.contains(cap) || enabled_.contains(cap)) return;
        if (std::ranges::any_of(requests_, [&](const auto& r) { return std::ranges::contains(r, cap); })) return;
        if (std::ranges::contains(batch, cap)) return;
        if (length + cap.size() + 1 > 400) {
            requests_.push_back(std::exchange(batch, {}));
            length = 0;
        }
        length += cap.size() + 1;
        batch.push_back(cap);
    };
    const bool idle = requests_.empty();
    for (const auto& cap : cfg_.caps) want(cap);
    if (!offered_.contains("draft/chathistory") && !offered_.contains("chathistory"))
        for (const auto& cap : cfg_.caps_without_history) want(cap);
    if (!logged_in_ && pick_mech() != Mech::none) want("sasl");
    if (!batch.empty()) requests_.push_back(std::move(batch));
    if (idle) next_request();
}

void Login::next_request() {
    if (requests_.empty()) {
        if (enabled_.contains("sasl") && !logged_in_ && mech_ == Mech::none && !answered_ && start_sasl()) return;
        settle();
        return;
    }
    std::string list;
    for (const auto& cap : requests_.front()) {
        if (!list.empty()) list += ' ';
        list += cap;
    }
    // with a colon also when it's one word: some servers only read it like that
    step_.send.push_back("CAP REQ :" + list);
}

void Login::settle() {
    if (cap_ended_ || phase_ != Phase::registering || mech_ != Mech::none || !requests_.empty()) return;
    if (cfg_.sasl_required && !logged_in_) {
        refuse("not logged in: the server has no SASL we can use");
        return;
    }
    cap_ended_ = true;
    if (!cfg_.away.empty() && enabled_.contains("draft/pre-away")) send("AWAY", {cfg_.away});
    send("CAP", {"END"});
}

// ── SASL ────────────────────────────────────────────────────────────────

std::string_view Login::name_of(Mech m) noexcept {
    switch (m) {
        case Mech::none:         return "";
        case Mech::external:     return "EXTERNAL";
        case Mech::scram_sha512: return "SCRAM-SHA-512";
        case Mech::scram_sha256: return "SCRAM-SHA-256";
        case Mech::scram_sha1:   return "SCRAM-SHA-1";
        case Mech::plain:        return "PLAIN";
    }
    return "";
}

Login::Mech Login::pick_mech() const {
    if (cfg_.sasl == LoginConfig::Sasl::off) return Mech::none;
    const auto it = offered_.find("sasl");
    if (it == offered_.end()) return Mech::none;
    // CAP 302 says which, 908 corrects it; a server that says neither has PLAIN
    const std::string_view known = mechs_ ? std::string_view{*mechs_} : std::string_view{it->second};
    if (cfg_.sasl == LoginConfig::Sasl::external)
        return known.empty() || lists(known, "EXTERNAL") ? Mech::external : Mech::none;
    for (const auto m : {Mech::scram_sha512, Mech::scram_sha256, Mech::scram_sha1, Mech::plain}) {
        const auto name = name_of(m);
        if (!cfg_.mechanism.empty() && cfg_.mechanism != name) continue;
        // a list we don't have: what was asked for by name, else PLAIN
        if (known.empty() ? cfg_.mechanism.empty() && m != Mech::plain : !lists(known, name)) continue;
        if (is_scram(m) ? !cfg_.nonce.empty() : cfg_.tls || cfg_.plain_without_tls) return m;
    }
    return Mech::none;
}

bool Login::start_sasl() {
    mech_ = pick_mech();
    incoming_.clear();
    if (mech_ == Mech::none) {
        if (cfg_.sasl == LoginConfig::Sasl::password && !cfg_.password.empty() && !cfg_.tls && !std::exchange(answered_, true))
            step_.events.push_back(event::SaslFailed{"the password isn't sent without TLS: the whole way could read it"});
        return false;
    }
    if (is_scram(mech_))
        scram_.emplace(mech_ == Mech::scram_sha512   ? ScramHash::sha512
                       : mech_ == Mech::scram_sha256 ? ScramHash::sha256
                                                     : ScramHash::sha1,
                       cfg_.account, cfg_.password, cfg_.nonce);
    send("AUTHENTICATE", {name_of(mech_)});
    return true;
}

void Login::authenticate(std::string_view payload) {
    const std::string text = base64(payload);
    std::string_view rest = text;
    while (rest.size() >= sasl_piece) {
        send("AUTHENTICATE", {rest.substr(0, sasl_piece)});
        rest.remove_prefix(sasl_piece);
    }
    send("AUTHENTICATE", {rest.empty() ? std::string_view{"+"} : rest});   // a short one ends it
}

void Login::on_authenticate(std::string_view chunk) {
    if (mech_ == Mech::none) return;
    if (chunk != "+") incoming_ += chunk;
    if (incoming_.size() > sasl_limit) {
        send("AUTHENTICATE", {"*"});
        sasl_failed("the server's challenge is too long");
        return;
    }
    if (chunk.size() == sasl_piece) return;   // more to come

    const auto challenge = unbase64(std::exchange(incoming_, {}));
    std::string_view why = challenge ? std::string_view{} : challenge.error();
    const bool begin = !std::exchange(answered_, true);
    if (why.empty()) {
        if (mech_ == Mech::external) authenticate(cfg_.account);
        else if (mech_ == Mech::plain)
            authenticate(cfg_.account + '\0' + cfg_.account + '\0' + cfg_.password);
        else if (begin) authenticate(scram_->first());
        else if (challenge->starts_with("v=")) {
            if (scram_->verify(*challenge)) authenticate("");
            else {
                refuse("the server didn't prove who it is (SCRAM)");
                return;
            }
        } else if (challenge->starts_with("e=")) why = "the server refused the login";
        else if (const auto reply = scram_->answer(*challenge)) authenticate(*reply);
        else why = reply.error();
    }
    if (!why.empty()) {
        send("AUTHENTICATE", {"*"});
        sasl_failed(std::string{why});
    }
}

void Login::sasl_failed(std::string why) {
    if (mech_ == Mech::none) return;   // after we gave up, the server says so too
    mech_ = Mech::none;
    answered_ = true;                  // once per connection
    if (cfg_.sasl_required && phase_ == Phase::registering) {
        refuse(std::move(why));
        return;
    }
    step_.events.push_back(event::SaslFailed{std::move(why)});
    settle();
}

// ── the nick ────────────────────────────────────────────────────────────

void Login::next_nick(bool taken, std::string_view why) {
    if (nicks_tried_ == 1 && nicks_made_up_ == 0) first_taken_ = taken;
    if (nicks_tried_ < cfg_.nicks.size()) {
        nick_ = cfg_.nicks[nicks_tried_++];
    } else if (taken && nicks_made_up_ < 10) {
        // nick_ first; then short with a digit, in case the server cut the _ off
        const std::string& base = cfg_.nicks.front();
        nick_ = nicks_made_up_ == 0 ? base + '_' : base.substr(0, 7) + static_cast<char>('0' + nicks_made_up_);
        ++nicks_made_up_;
    } else {
        refuse(std::string{why});
        return;
    }
    send("NICK", {nick_});
}

}  // namespace nx::irc
