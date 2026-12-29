// SPDX-License-Identifier: MIT
// Numbered answers. Those that change what we know are taken in here; all the
// rest goes to the person as it is.
#include <algorithm>
#include <utility>

#include "network.hpp"

namespace nx::client {
namespace {
std::string text(std::string_view s) { return std::string{s}; }
}  // namespace

/// Where it was asked, else the buffer it's about, else the server's.
void Network::server_says(const Message& m, bool error, std::optional<BufferId> where) {
    if (!where) where = ctx_.answer_to;
    if (!where && m.numeric)
        for (std::size_t i = 1; !where && i < std::min<std::size_t>(m.params().size(), 3); ++i)
            if (const auto* b = find(m.param(i)); b && b->kind == Buffer::Kind::channel) where = b->id;
    happened::ServerSays what{text(m.command), {}, error};
    for (const auto p : m.params()) what.params.emplace_back(p);
    if (m.numeric && !what.params.empty()) what.params.erase(what.params.begin());   // our own nick
    emit(where.value_or(BufferId::server), std::move(what));
}

void Network::on_numeric(const Message& m) {
    auto* const channel = find(m.param(1));   // where most of them have it
    const auto friends = [&](bool now_online) {
        for (auto rest = m.param(1); !rest.empty();) {
            const auto who = irc::Source::parse(next_item(rest, ','));
            const auto name = key(who.nick);
            if (is_lost(who.nick)) regain_signal(!now_online);
            if (who.empty() || not_news(who.nick) || (now_online ? !online_.insert(name).second : !online_.erase(name))) continue;
            emit(BufferId::server, happened::Online{text(who.nick), now_online});
        }
    };
    const auto mask = [&](char mode, std::size_t first) {
        emit(ctx_.answer_to.value_or(channel ? channel->id : BufferId::server),
             happened::MaskRow{mode, text(m.param(first)), text(m.param(first + 1)), parse_unix(m.param(first + 2))});
    };
    const auto mask_end = [&](char mode) {
        emit(ctx_.answer_to.value_or(channel ? channel->id : BufferId::server), happened::MaskEnd{mode});
    };

    switch (m.numeric) {
        case 1: server_name_ = m.source.nick; break;
        case 5: {
            const auto before = support_.casemapping();
            support_.apply(m);
            if (support_.casemapping() != before) refold(before);
            if (const auto id = support_.get("BOUNCER_NETID"); id && !id->empty()) {
                bouncer_.bound = *id;
                bouncer_is(Bouncer::Kind::soju);
            }
            break;
        }
        case 376: case 422:   // the end of the greeting, or none
            server_says(m, false);
            return ready();

        case 305: case 306:
            away_ = m.numeric == 306;
            if (auto* me = find_person(nick_)) me->away = away_;
            emit(BufferId::server, happened::SelfAway{away_});
            break;
        case 301:   // someone we wrote to is away
            if (auto* p = find_person(m.param(1))) p->away = true;
            return server_says(m, false, channel ? std::optional{channel->id} : std::nullopt);

        case 303: {   // ISON: everyone who isn't in it is gone
            if (isons_ == 0 || ctx_.answer_to) return server_says(m, false);   // someone typed it
            for (auto rest = m.last(); !rest.empty();) {
                const auto nick = next_word(rest);
                if (nick.empty()) continue;
                here_.insert(key(nick));
                if (!not_news(nick) && online_.insert(key(nick)).second) emit(BufferId::server, happened::Online{text(nick), true});
            }
            if (--isons_ > 0) return;   // the others are in the next one
            const auto here = std::exchange(here_, {});
            for (const auto& nick : rules_->friends)
                if (const auto name = key(nick); !here.contains(name) && online_.erase(name))
                    emit(BufferId::server, happened::Online{nick, false});
            if (!lost_.nick.empty()) regain_signal(!here.contains(key(lost_.nick)));
            return;
        }
        case 730: return friends(true);
        case 731: return friends(false);
        case 760: case 761: case 766: case 770: case 771: case 772: case 774: return on_metadata_numeric(m);

        case 324: {
            if (!channel) break;
            channel->modes.clear();
            const auto rest = m.params().subspan(std::min<std::size_t>(3, m.params().size()));
            for (const auto& change : support_.parse_modes(m.param(2), rest))
                if (change.adding) channel->modes[change.mode] = change.arg;
            if (const auto it = channel->modes.find('k'); it != channel->modes.end() && !it->second.empty() &&
                it->second != "*")   // hidden from those who aren't ops
                channel->key = it->second;
            std::string modes;
            for (const auto p : m.params().subspan(std::min<std::size_t>(2, m.params().size())))
                modes.append(modes.empty() ? "" : " ").append(p);
            return emit(channel->id, happened::ChannelModes{std::move(modes), !std::exchange(channel->asked_modes, false)});
        }
        case 329:
            if (!channel) break;
            return emit(channel->id, happened::ChannelMade{parse_unix(m.param(2)), !std::exchange(channel->asked_made, false)});
        case 331: case 332:
            if (!channel) break;
            channel->topic = m.numeric == 332 ? m.param(2) : std::string_view{};
            return emit(channel->id, happened::TopicChanged{{}, channel->topic});
        case 333:
            if (!channel) break;
            channel->topic_by = m.param(2);
            channel->topic_at = parse_unix(m.param(3));
            return emit(channel->id, happened::TopicSetBy{channel->topic_by, channel->topic_at});
        case 353: case 366: return on_names(m);
        case 352: case 354: case 315: return on_who(m);

        case 321: return;
        case 322: {
            int users = 0;
            for (const char c : m.param(2)) users = c >= '0' && c <= '9' ? std::min(users * 10 + (c - '0'), 99'999'999) : 0;
            return emit(ctx_.answer_to.value_or(BufferId::server),
                        happened::ListRow{text(m.param(1)), users, text(m.param(3))});
        }
        case 323: return emit(ctx_.answer_to.value_or(BufferId::server), happened::ListEnd{});

        case 367: return mask('b', 2);
        case 368: return mask_end('b');
        case 348: return mask('e', 2);
        case 349: return mask_end('e');
        case 346: return mask('I', 2);
        case 347: return mask_end('I');
        case 728: return mask(m.param(2).empty() ? 'q' : m.param(2).front(), 3);
        case 729: return mask_end(m.param(2).empty() ? 'q' : m.param(2).front());

        case 396:   // our host is hidden behind another
            if (auto* me = find_person(nick_)) me->host = m.param(1);
            break;
        case 900:
            account_ = m.param(2);
            server_says(m, false);
            if (join_at_) join_wanted();
            return;
        case 901: account_.clear(); break;

        case 432: case 433: case 435: case 436: case 437: case 438: case 447:
            if (regain_refused(m)) return;
            break;

        // can't join: not now, and not again on the next reconnect
        case 403: case 405: case 471: case 473: case 474: case 475: case 476: case 477: case 489:
            joins_typed_.erase(key(m.param(1)));
            keys_typed_.erase(key(m.param(1)));
            if (channel && !channel->joined) channel->wanted = false;
            break;
        // it didn't take what we said
        case 401: case 402: case 404: case 407: case 408: case 412: case 415: case 416: case 417: case 531:
            for (auto& [id, b] : buffers_) {
                const bool labelled = !ctx_.label.empty();
                const auto gone = std::erase_if(b.sending, [&](const Sending& s) {
                    return labelled ? s.label == ctx_.label : support_.same(s.target, m.param(1));
                });
                if (gone) emit(id, happened::SendingChanged{});
            }
            // a chat with someone who isn't there says so itself
            if (channel) return server_says(m, true, channel->id);
            break;
        case 421:   // a command of our own it doesn't know: nobody asked
            if (m.param(1) == "METADATA") return metadata_unknown();
            if (!ctx_.answer_to && (m.param(1) == "CHATHISTORY" || m.param(1) == "MARKREAD" || m.param(1) == "MONITOR"))
                return;
            break;
        default: break;
    }
    server_says(m, m.numeric >= 400 && m.numeric < 600);
}

}  // namespace nx::client
