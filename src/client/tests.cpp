// SPDX-License-Identifier: MIT
// nx::client against a server played by hand: lines in, lines and events out.
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "encoding.hpp"
#include "network.hpp"

using namespace nx::client;
using namespace std::chrono_literals;
namespace ev = nx::client::happened;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

/// A network and what came out of it last.
struct Table {
    Network net;
    Time    now{std::chrono::seconds{1'800'000'000}};
    Step    last;

    explicit Table(Settings s = basics(), Rules r = {}) : net(std::move(s), std::make_shared<const Rules>(std::move(r))) {}

    static Settings basics() {
        Settings s;
        s.login.nicks = {"me"};
        s.login.user = "me";
        s.login.realname = "Me";
        return s;
    }

    Table& take(Step s) { last = std::move(s); return *this; }
    Table& line(std::string_view l) { return take(net.line(l, now)); }
    Table& type(std::string_view where, std::string_view words) { return take(net.input(id(where), words, now)); }
    [[nodiscard]] BufferId id(std::string_view name) const {
        const auto* b = net.buffer(name);
        return b ? b->id : BufferId::server;
    }

    /// Through the greeting, with these capabilities and features.
    Table& connect(std::string_view caps = "", std::string_view features = "") {
        take(net.opened({}, now));
        line(":irc.test CAP * LS :" + std::string{caps});
        for (int round = 0; round < 10; ++round) {
            std::string asked;
            for (const auto& o : last.send)
                if (o.line.starts_with("CAP REQ ")) asked = o.line.substr(8);
            if (asked.empty()) break;
            if (asked.starts_with(':')) asked.erase(0, 1);
            line(":irc.test CAP * ACK :" + asked);
        }
        line(":irc.test 001 me :Welcome");
        if (!features.empty()) line(":irc.test 005 me " + std::string{features} + " :are supported");
        return line(":irc.test 422 me :No MOTD");
    }
    Table& join(std::string_view channel, std::string_view names) {
        const std::string c{channel};
        line(":me!~me@home JOIN " + c);
        const auto joined = last;
        line(":irc.test 353 me = " + c + " :" + std::string{names});
        line(":irc.test 366 me " + c + " :End");
        const auto end = last;
        line(":irc.test 315 me " + c + " :End");
        last = joined;
        last.send.insert(last.send.end(), end.send.begin(), end.send.end());
        return *this;
    }

    [[nodiscard]] bool sent(std::string_view l) const { return std::ranges::contains(last.send, l, &Outgoing::line); }
    [[nodiscard]] bool sent_like(std::string_view part) const {
        return std::ranges::any_of(last.send, [&](const auto& o) { return o.line.contains(part); });
    }
    template <class E> [[nodiscard]] std::vector<const Event*> events() const {
        std::vector<const Event*> out;
        for (const auto& e : last.events)
            if (std::holds_alternative<E>(e.what)) out.push_back(&e);
        return out;
    }
    template <class E> [[nodiscard]] const E* only() const {
        const auto all = events<E>();
        return all.size() == 1 ? &std::get<E>(all.front()->what) : nullptr;
    }
    template <class E> [[nodiscard]] BufferId where() const {
        const auto all = events<E>();
        return all.size() == 1 ? all.front()->where : BufferId{99999};
    }
};

static void encodings() {
    const auto cyrillic = Encoding::named("CP1251 (Cyrillic)");
    CHECK(cyrillic && cyrillic->decode("\xcf\xf0\xe8") == "\xd0\x9f\xd1\x80\xd0\xb8" && cyrillic->encode("\xd0\x9f\xd1\x80\xd0\xb8 \xe2\x98\xba!") == "\xcf\xf0\xe8 ?!");
    CHECK(cyrillic->decode("\xd0\x9f") == "\xd0\x9f");       // it's UTF-8 already
    CHECK(Encoding::named("")->name() == "UTF-8" && Encoding::named("UTF-8 (Unicode)")->encode("\xe2\x98\xba") == "\xe2\x98\xba");
    CHECK(!Encoding::named("KLINGON-1") && !Encoding::named("UTF-16") && !Encoding::named("EBCDIC-US"));
    const auto japanese = Encoding::named("ISO-2022-JP");
    CHECK(japanese && japanese->encode("a\xe3\x81\x82").ends_with("\x1b(B"));   // ASCII again after it
}

static void helpers() {
    CHECK(to_utf8("caf\xc3\xa9 \xf0\x9f\x90\xb1") == "caf\xc3\xa9 \xf0\x9f\x90\xb1");
    CHECK(to_utf8("caf\xe9 \x80") == "caf\xc3\xa9 \xe2\x82\xac");
    CHECK(to_utf8("\xed\xa0\x80") == "\xc3\xad\xc2\xa0\xe2\x82\xac" && to_utf8("\xc0\xaf") == "\xc3\x80\xc2\xaf" && to_utf8("\xe2\x82") == "\xc3\xa2\xe2\x80\x9a");
    CHECK(strip_codes("\x02" "a\x03" "04,05b\x0f", true, false) == "\x02" "ab\x0f" && strip_codes("\x02" "a\x03" "04,05b", false, true) == "a\x03" "04,05b");
    const auto t = parse_time("2026-01-31T12:30:59.120Z");
    CHECK(t && format_time(*t) == "2026-01-31T12:30:59.120Z");
    CHECK(parse_time("2026-01-31T12:30:59Z"));
    CHECK(!parse_time("2026-02-31T12:30:59Z") && !parse_time("2026-01-31") && !parse_time("") && !parse_time("2026-01-31T12:30:59.1"));
    CHECK(parse_unix("1800000000") == Time{1'800'000'000s} && parse_unix("99999999999999999999") == Time{} && parse_unix("99999999999") == Time{});
    CHECK(!parse_time("9999-01-31T12:30:59Z") && !parse_time("1601-01-31T12:30:59Z"));

    constexpr auto m = nx::irc::CaseMapping::rfc1459;
    CHECK(mask_matches("*!*@*.example.org", "Bob!b@a.Example.org", m));
    CHECK(mask_matches("b?b!*", "bob!x@y", m) && !mask_matches("b?b", "bb", m) && mask_matches("**", "", m));
    CHECK(mask_matches("*a*b*c", "xxaxxbxxbxxc", m) && !mask_matches("*a*b*c", "xxaxxbxxd", m));

    CHECK(plain_text("\x02" "a\x02 \x03" "04,12b\x03 \x04" "ff0000c\x0f,1") == "a b c,1");
    CHECK(plain_text("\x03" "4,x") == ",x");

    CHECK(has_word("bob: hi", "bob") && has_word("hi BOB!", "bob") && !has_word("bobby", "bob") && !has_word("kbob", "bob"));
    CHECK(has_word("hey [x]", "[x]") && !has_word("", "bob") && !has_word("éb", "b"));

    const std::string emoji = "ab👍👍👍";
    std::string joined;
    for (const auto piece : cut(emoji, 7)) {
        CHECK(piece.size() <= 7 && (static_cast<unsigned char>(piece[0]) & 0xC0) != 0x80);
        joined += piece;
    }
    CHECK(joined == emoji);
    CHECK(cut("hello big world", 11)[0] == "hello big ");
    CHECK(cut(std::string(50, '\x80'), 10).size() == 5);   // not UTF-8, and it ends
    CHECK(cut("", 10).size() == 1);
}

static void joining() {
    auto s = Table::basics();
    s.channels = {{"#open", ""}, {"#locked", "sesame"}};
    Table t{s};
    t.connect("multi-prefix extended-join", "PREFIX=(ov)@+ CHANTYPES=# WHOX");
    CHECK(t.sent("JOIN #locked,#open sesame"));

    t.join("#open", "@alice +bob me @+carol");
    const auto& b = *t.net.buffer("#OPEN");
    CHECK(b.joined && b.members.size() == 4);
    CHECK(t.net.prefix(b, "Alice") == '@' && t.net.prefix(b, "bob") == '+' && t.net.prefix(b, "me") == 0);
    CHECK(b.members.at("carol") == "ov");
    CHECK(t.sent("MODE #open") && t.sent_like("WHO #open %tcuhnfar,152"));
    CHECK(t.only<ev::Joined>() && t.only<ev::Joined>()->own);

    t.line(":irc.test 354 me 152 #open ~a a.host alice G@ alice_acc :Alice L");
    CHECK(t.only<ev::ServerSays>() && t.only<ev::MembersKnown>());   // it's shown: our own WHO has ended. And she's away now
    CHECK(t.net.person("alice")->away && t.net.person("alice")->account == "alice_acc");
    CHECK(t.net.person("alice")->realname == "Alice L");

    t.line(":dave!d@d.host JOIN #open dave_acc :Dave");
    CHECK(t.only<ev::Joined>()->account == "dave_acc" && t.net.person("dave")->host == "d.host");
    t.line(":alice!a@a MODE #open +v-o+o dave carol bob");
    CHECK(b.members.at("dave") == "v" && b.members.at("carol") == "v" && b.members.at("bob") == "ov");
    t.line(":alice!a@a MODE #open +kl-b key 10 *!*@x");
    CHECK(b.key == "key" && b.modes.at('l') == "10" && !b.modes.contains('b'));

    t.line(":dave!d@d NICK david");
    CHECK(!t.net.person("dave") && t.net.person("david")->nick == "david" && b.members.contains("david"));
    t.line(":me!m@m NICK me2");
    CHECK(t.net.nick() == "me2" && t.events<ev::NickChanged>().size() == 2);
    t.line(":alice!a@a KICK #open david :bye");
    CHECK(!t.net.person("david") && t.only<ev::Kicked>()->why == "bye");
    t.line(":bob!b@b QUIT :gone");
    CHECK(!t.net.person("bob") && t.where<ev::Quit>() == b.id);
    t.line(":alice!a@a TOPIC #open :new topic");
    CHECK(b.topic == "new topic" && b.topic_by == "alice");

    // the connection goes; we come back to where we were, with the key it has now
    t.take(t.net.closed(t.now));
    CHECK(!b.joined && b.members.empty() && !t.net.person("alice"));
    t.connect();
    CHECK(t.sent("JOIN #open,#locked key,sesame"));
    t.join("#open", "me");
    t.line(":me!m@m PART #open");
    t.take(t.net.closed(t.now));
    t.net.settings(Table::basics());
    t.connect();
    CHECK(!t.sent_like("JOIN"));   // left it: stay away
}

static void casemapping() {
    Table t;
    t.connect("", "CASEMAPPING=ascii");
    t.join("#a[", "me x[ x{");
    CHECK(t.net.buffer("#a[")->members.size() == 3 && !t.net.buffer("#a{"));
    // it changes its mind: nobody gets lost
    t.line(":irc.test 005 me CASEMAPPING=rfc1459 :are supported");
    CHECK(t.net.buffer("#a{") && t.net.buffer("#a{")->members.contains("me"));
    t.take(t.net.closed(t.now));
}

static void talking() {
    Table t;
    t.connect("", "STATUSMSG=@+");
    t.join("#c", "me @alice");
    t.line(":alice!a@a PRIVMSG #c :hello me, you");
    CHECK(t.only<ev::Said>()->mention && t.where<ev::Said>() == t.id("#c"));
    t.line(":alice!a@a PRIVMSG #c :\x01" "ACTION waves\x01");
    CHECK(t.only<ev::Said>()->kind == ev::Said::Kind::action && t.only<ev::Said>()->text == "waves");
    t.line(":alice!a@a PRIVMSG #c :\x01" "ACTION");
    CHECK(t.only<ev::Said>()->text.empty());
    t.line(":alice!a@a PRIVMSG @#c :ops only");
    CHECK(t.only<ev::Said>()->only == '@' && t.where<ev::Said>() == t.id("#c"));
    t.line(":bob!b@b PRIVMSG me :psst");
    CHECK(t.net.buffer("bob") && t.where<ev::Said>() == t.id("bob") && t.only<ev::BufferOpened>());
    t.line(":bob!b@b NICK rob");
    CHECK(t.net.buffer("rob") && !t.net.buffer("bob") && t.only<ev::Renamed>());
    t.line(":eve!e@e NOTICE me :a notice opens nothing");
    CHECK(!t.net.buffer("eve") && t.where<ev::Said>() == BufferId::server);

    // no echo: shown at once
    t.type("#c", "hi there");
    CHECK(t.sent("PRIVMSG #c :hi there") && t.only<ev::Said>()->own);
    t.type("#c", "/me jumps");
    CHECK(t.sent("PRIVMSG #c :\x01" "ACTION jumps\x01"));
    t.type("#c", "/msg alice secret");
    CHECK(t.sent("PRIVMSG alice :secret") && t.where<ev::Said>() == t.id("#c") && t.only<ev::Said>()->target == "alice");
    t.line(":bob!b@b NOTICE me :psst");
    CHECK(t.where<ev::Said>() == BufferId::server);
    (void)t.net.focus(t.id("#c"), t.now);
    (void)t.net.focus(std::nullopt, t.now);   // the window isn't in front, the tab in it still is
    t.line(":bob!b@b NOTICE me :psst");
    CHECK(t.where<ev::Said>() == t.id("#c"));
    t.type("#c", "/msg . again");
    CHECK(t.sent("PRIVMSG alice :again"));
    t.type("#c", "one\ntwo\r\n\nthree");
    CHECK(t.last.send.size() == 3 && t.sent("PRIVMSG #c :two"));
    t.type("#c", std::string(1000, 'x'));
    CHECK(t.last.send.size() == 3);
    for (const auto& o : t.last.send) CHECK(o.line.size() + std::string{":me!~me@home "}.size() + 2 <= 512);
    t.type("", "to nobody");
    CHECK(t.last.send.empty() && t.only<ev::Told>());

    t.line(":me!m@m KICK #c me");   // by ourselves, why not
    t.type("#c", "hello?");
    CHECK(t.last.send.empty() && t.only<ev::Told>());
}

static void echo() {
    Table t;
    t.connect("echo-message message-tags batch labeled-response");
    t.join("#c", "me alice");
    t.take(t.net.focus(t.id("#c"), t.now));
    t.type("#c", "first");
    CHECK(t.last.send.size() == 1 && t.last.send[0].line.starts_with("@label=") && t.last.send[0].focused);
    const auto label = t.last.send[0].line.substr(0, t.last.send[0].line.find(' '));
    CHECK(t.net.buffer("#c")->sending.size() == 1 && !t.only<ev::Said>());
    t.line(label + ";msgid=m1 :me!m@m PRIVMSG #c :fir**st");   // the server changed it
    CHECK(t.net.buffer("#c")->sending.empty() && t.only<ev::Said>()->own && t.last.events.back().msgid == "m1");

    t.type("#c", "/msg alice psst");
    const auto away = t.last.send[0].line.substr(0, t.last.send[0].line.find(' '));
    t.line(away + " :me!m@m PRIVMSG alice :psst");
    CHECK(!t.net.buffer("alice") && t.where<ev::Said>() == t.id("#c"));
    t.line(":me!m@m PRIVMSG alice :from my phone");
    CHECK(t.net.buffer("alice") && t.where<ev::Said>() == t.id("alice"));

    t.type("#c", "refused");
    const auto no = t.last.send[0].line.substr(0, t.last.send[0].line.find(' '));
    t.line(no + " :irc.test 404 me #c :Cannot send to channel");
    CHECK(t.net.buffer("#c")->sending.empty() && t.only<ev::ServerSays>()->error);
    t.type("#c", "never arrives");
    t.take(t.net.closed(t.now));
    CHECK(t.only<ev::Unsent>() && t.only<ev::Unsent>()->texts == std::vector<std::string>{"never arrives"});

    // without labels: by its text, and what went before it is there too
    Table u;
    u.connect("echo-message");
    u.join("#c", "me");
    u.type("#c", "a"), u.type("#c", "b"), u.type("#c", "c");
    u.line(":me!m@m PRIVMSG #c :b");
    CHECK(u.net.buffer("#c")->sending.size() == 1 && u.net.buffer("#c")->sending[0].text == "c");
}

static void answers() {
    Table t;
    t.connect("message-tags batch labeled-response");
    t.join("#c", "me");
    t.type("#c", "/quote WHOIS bob");
    const auto label = t.last.send[0].line.substr(0, t.last.send[0].line.find(' '));
    t.line(label + " :irc.test BATCH +x labeled-response");
    t.line("@batch=x :irc.test 311 me bob b b.host * :Bob");
    CHECK(t.where<ev::ServerSays>() == t.id("#c") && t.only<ev::ServerSays>()->params.front() == "bob");
    t.line(":irc.test BATCH -x");
    t.line(":irc.test 311 me bob b b.host * :Bob");
    CHECK(t.where<ev::ServerSays>() == BufferId::server);
    t.line(":irc.test FAIL JOIN BAD #c :No");
    CHECK(t.where<ev::ServerSays>() == t.id("#c"));

    t.type("#c", "/set gui_theme frost");
    CHECK(t.last.unhandled.size() == 1 && t.last.unhandled[0].name == "set" && t.last.unhandled[0].args == "gui_theme frost");
    t.type("#c", "/kick");
    CHECK(t.only<ev::Told>()->text == "Usage: /kick <nick> [<reason>]");
    t.type("", "/kick bob");
    CHECK(t.only<ev::Told>() && t.last.send.empty());
    t.type("#c", "/quote a\nQUIT");
    CHECK(t.last.send.empty());
}

static void metadata() {
    auto s = Table::basics();
    s.display_name = "Me Myself";
    s.channels = {{"#c", ""}};
    Table t{s};
    t.connect("batch draft/metadata-2=max-subs=50");
    CHECK(t.sent("METADATA * SUB display-name avatar pronouns status homepage") && t.sent("METADATA * SET display-name :Me Myself"));
    const auto at = [&](std::string_view part) {
        return std::ranges::find_if(t.last.send, [&](const auto& o) { return o.line.contains(part); }) - t.last.send.begin();
    };
    CHECK(at("SUB") < at("JOIN #c"));
    t.line(":irc.test 761 me me display-name * :Me Myself");   // our own: nobody asked
    CHECK(t.last.events.empty() && t.net.about("ME", "display-name") == "Me Myself");
    t.line(":irc.test FAIL METADATA KEY_INVALID homepage :Invalid key");
    CHECK(t.last.events.empty());

    t.join("#c", "me alice");
    t.line(":irc.test METADATA alice display-name * :Alice L");
    CHECK(t.only<ev::AboutChanged>()->value == "Alice L" && t.where<ev::AboutChanged>() == t.id("#c"));
    t.line(":irc.test METADATA alice display-name * :Alice L");
    CHECK(t.last.events.empty());   // no news
    t.line(":alice!a@a NICK al");
    CHECK(t.net.about("al", "display-name") == "Alice L" && t.net.about("alice", "display-name").empty());
    t.line(":irc.test METADATA al display-name * :");
    CHECK(t.only<ev::AboutChanged>()->value.empty() && t.net.about("al", "display-name").empty());
    t.line(":irc.test METADATA al status * :busy");
    t.line(":al!a@a PART #c");
    CHECK(t.net.about("al", "status").empty());

    // answers without a label go where it was asked, all of them
    t.type("#c", "/metadata bob");
    CHECK(t.sent("METADATA bob LIST"));
    t.line(":irc.test BATCH +1 metadata bob");
    t.line("@batch=1 :irc.test 761 me bob status * :here");
    CHECK(t.where<ev::ServerSays>() == t.id("#c"));
    t.line("@batch=1 :irc.test 761 me bob pronouns * :he/him");
    CHECK(t.where<ev::ServerSays>() == t.id("#c"));
    t.line(":irc.test BATCH -1");
    CHECK(t.last.events.empty());
    t.type("#c", "/metadata");
    t.line(":irc.test BATCH +2 metadata me");
    t.line(":irc.test BATCH -2");
    CHECK(t.only<ev::Told>() && t.where<ev::Told>() == t.id("#c"));
    t.type("#c", "/metadata set status back on Monday");
    CHECK(t.sent("METADATA * SET status :back on Monday"));
    t.line(":irc.test FAIL METADATA LIMIT_REACHED :Too many");
    CHECK(t.where<ev::ServerSays>() == t.id("#c"));
    t.type("#c", "/metadata #c unset url");
    CHECK(t.sent("METADATA #c SET url"));
    t.type("#c", "/metadata bob frob");
    CHECK(t.last.send.empty() && t.only<ev::Told>());

    // too much at once: asked for again
    t.line(":irc.test 774 me #c 4");
    CHECK(t.last.events.empty());
    t.take(t.net.tick(t.now += 3s));
    CHECK(!t.sent("METADATA #c SYNC"));
    t.take(t.net.tick(t.now += 2s));
    CHECK(t.sent("METADATA #c SYNC"));

    // offered by a bouncer, unknown to the network
    t.type("#c", "/displayname X");
    t.line(":irc.test 421 me METADATA :Unknown command");
    CHECK(!t.events<ev::Told>().empty() && t.events<ev::ServerSays>().empty());
    t.type("#c", "/displayname X");
    CHECK(t.last.send.empty() && t.only<ev::Told>());

    s.metadata = false;
    Table off{s};
    off.connect("batch draft/metadata-2");
    CHECK(!off.sent_like("METADATA") && !off.net.has("draft/metadata-2"));
}

static void modern() {
    Table t;
    t.connect("message-tags batch draft/multiline=max-bytes=40,max-lines=3 draft/message-redaction draft/read-marker");
    t.join("#c", "me alice bob");
    t.line("@msgid=a1 :alice!a@a PRIVMSG #c :look");
    t.line("@+draft/react=👍;+draft/reply=a1 :bob!b@b TAGMSG #c");
    CHECK(t.only<ev::Reacted>()->emoji == "👍" && t.only<ev::Reacted>()->msgid == "a1" && t.only<ev::Reacted>()->added);
    t.line("@+typing=active :bob!b@b TAGMSG #c");
    CHECK(t.only<ev::Typing>());
    t.type("#c", "/react alice heart");
    CHECK(t.sent("@+draft/react=❤️;+draft/reply=a1 TAGMSG #c") && t.only<ev::Reacted>());
    t.type("#c", "/reply alice yes");
    CHECK(t.sent("@+draft/reply=a1 PRIVMSG #c :yes") && t.only<ev::Said>()->reply_to == "a1");
    t.type("#c", "/delete alice spam");
    CHECK(t.sent("REDACT #c a1 :spam"));
    t.line(":me!m@m REDACT #c a1 :spam");
    CHECK(t.only<ev::Deleted>()->text == "look" && t.only<ev::Deleted>()->who == "alice");
    t.type("#c", "/react alice heart");
    CHECK(t.only<ev::Told>());   // it's gone

    t.line("@msgid=long;time=2027-01-15T08:00:01.000Z :alice!a@a BATCH +m draft/multiline #c");
    t.line("@batch=m :alice!a@a PRIVMSG #c :one");
    t.line("@batch=m;draft/multiline-concat :alice!a@a PRIVMSG #c :and");
    t.line("@batch=m :alice!a@a PRIVMSG #c :two");
    CHECK(t.last.events.empty());
    t.line(":alice!a@a BATCH -m");
    CHECK(t.only<ev::Said>()->text == "oneand\ntwo" && t.last.events.back().msgid == "long");

    // reading it tells our other devices, once
    t.take(t.net.focus(t.id("#c"), t.now));
    CHECK(t.sent_like("MARKREAD #c timestamp="));
    t.take(t.net.tick(t.now));
    CHECK(!t.sent_like("MARKREAD"));

    // off unless it's on
    t.take(t.net.typing(t.id("#c"), true, t.now));
    CHECK(t.last.send.empty());

    auto s = Table::basics();
    s.multiline = s.typing = true;
    Table u{s};
    u.connect("message-tags batch draft/multiline=max-bytes=40,max-lines=3", "CLIENTTAGDENY=*,-draft/reply");
    u.join("#c", "me");
    u.type("#c", "a\nb\n\nc\nd");   // three lines at most in one
    CHECK(u.last.send.size() == 9 && u.last.send[0].line.starts_with("BATCH +"));
    CHECK(u.events<ev::Said>().size() == 2);
    u.take(u.net.typing(u.id("#c"), true, u.now));
    CHECK(u.last.send.empty());   // the server would drop it
}

static void history() {
    Table t;
    t.connect("message-tags server-time batch draft/chathistory draft/event-playback", "CHATHISTORY=50");
    CHECK(t.sent_like("CHATHISTORY TARGETS timestamp="));
    t.join("#c", "me alice");
    CHECK(t.sent("CHATHISTORY LATEST #c * 50"));
    t.line("@time=2027-01-15T08:00:00.000Z;msgid=x1 :alice!a@a PRIVMSG #c :live");

    t.line(":irc.test BATCH +h chathistory #c");
    t.line("@batch=h;time=2027-01-15T07:00:00.000Z;msgid=x0 :zed!z@z PRIVMSG #c :me: earlier");
    CHECK(t.last.events.size() == 1 && t.last.events[0].missed);
    t.line("@batch=h;time=2027-01-15T07:00:01.000Z :zed!z@z PART #c :bye");
    CHECK(t.only<ev::Parted>());
    t.line("@batch=h;time=2027-01-15T07:00:02.000Z :alice!a@a QUIT :bye");
    CHECK(t.net.person("alice"));   // that was then
    t.line("@batch=h;time=2027-01-15T08:00:00.000Z;msgid=x1 :alice!a@a PRIVMSG #c :live");
    CHECK(t.last.events.empty());   // we have that one
    t.line("@batch=h;time=2027-01-15T07:30:00.000Z :zed!z@z PRIVMSG #c :\x01VERSION\x01");
    CHECK(t.last.events.empty() && t.last.send.empty());
    t.line(":irc.test BATCH -h");
    CHECK(t.only<ev::OldLines>()->count == 3 && t.only<ev::OldLines>()->said == 1 && !t.only<ev::OldLines>()->older);

    t.take(t.net.older(t.id("#c"), t.now, t.now));
    CHECK(t.sent_like("CHATHISTORY BEFORE #c timestamp="));
    t.take(t.net.older(t.id("#c"), t.now, t.now));
    CHECK(t.last.send.empty());     // one at a time
    t.line(":irc.test BATCH +i chathistory #c");
    t.line(":irc.test BATCH -i");
    CHECK(t.only<ev::OldLines>()->count == 0 && t.only<ev::OldLines>()->older);
    t.take(t.net.older(t.id("#c"), t.now, t.now));
    t.line(":irc.test FAIL CHATHISTORY INVALID_TARGET BEFORE #c :No");   // not waited for, and it can be asked again
    CHECK(t.only<ev::OldLines>()->count == 0 && t.only<ev::OldLines>()->older);
    t.take(t.net.older(t.id("#c"), t.now, t.now));
    CHECK(t.sent_like("CHATHISTORY BEFORE #c"));

    t.line("CHATHISTORY TARGETS friend 2027-01-15T06:00:00.000Z");
    CHECK(t.sent_like("CHATHISTORY LATEST friend timestamp="));
    t.line(":irc.test BATCH +q chathistory friend");
    CHECK(!t.net.buffer("friend"));     // not before there's something to show
    t.line("@batch=q;time=2027-01-15T06:00:00.000Z :friend!f@f PRIVMSG me :are you there?");
    CHECK(t.net.buffer("friend") && t.only<ev::Said>());
    t.line(":irc.test BATCH -q");
    CHECK(t.only<ev::OldLines>()->said == 1 && t.where<ev::OldLines>() == t.id("friend"));

    // since the last line we have
    t.take(t.net.closed(t.now));
    t.connect("message-tags server-time batch draft/chathistory");
    t.line(":me!m@m JOIN #c");
    CHECK(t.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:00:00.000Z 100"));

    // all that was missed, a page at a time
    const auto pages = [](const std::string& features, bool ids, int full) {
        Table u;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=2" + features);
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":me!m@m PART #c");
        u.line(":me!m@m JOIN #c");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:00:00.000Z 2"));
        for (int page = 0; page <= full; ++page) {
            u.line(":irc.test BATCH +h chathistory #c");
            for (int i = page * 2; i < page * 2 + (page < full ? 2 : 1); ++i)
                u.line("@batch=h;time=2027-01-15T09:00:0" + std::to_string(i) + ".000Z" + (ids ? ";msgid=m" + std::to_string(i) : "") + " :a!a@a PRIVMSG #c :missed " + std::to_string(i));
            u.line(":irc.test BATCH -h");
            if (page < full) {
                CHECK(u.last.events.empty());
                const auto n = std::to_string(page * 2 + 1);
                const auto before = std::to_string(page * 2);
                CHECK(u.sent("CHATHISTORY AFTER #c " + (ids && !features.contains("timestamp") ? "msgid=m" + n : "timestamp=2027-01-15T09:00:0" + before + ".999Z") + " 2"));
            }
        }
        CHECK(u.only<ev::OldLines>()->said == full * 2 + 1 && u.last.send.empty());
    };
    pages("", true, 3);
    pages("", false, 2);
    pages(" MSGREFTYPES=timestamp", true, 2);
    {   // as big a page as the server gives, for what was missed only
        Table u;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=1000");
        u.join("#c", "me");
        CHECK(u.sent("CHATHISTORY LATEST #c * 100"));
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":me!m@m PART #c");
        u.line(":me!m@m JOIN #c");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:00:00.000Z 1000"));
    }
    {   // the same page again and again: it gives up
        Table u;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=1");
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":me!m@m PART #c");
        u.line(":me!m@m JOIN #c");
        u.line(":irc.test BATCH +h chathistory #c");
        u.line("@batch=h;time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":irc.test BATCH -h");
        CHECK(u.last.send.empty() && u.only<ev::OldLines>()->said == 0);
    }
    {   // more at the time a page ended: it's asked from just before, and what we have isn't shown again
        Table u;
        u.connect("message-tags server-time batch draft/chathistory draft/event-playback", "CHATHISTORY=3 MSGREFTYPES=timestamp");
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":me!m@m PART #c").line(":me!m@m JOIN #c");
        const std::string at = "@batch=h;time=2027-01-15T09:00:00.000Z :";
        u.line(":irc.test BATCH +h chathistory #c");
        u.line("@batch=h;time=2027-01-15T08:30:00.000Z :a!a@a PRIVMSG #c :one");
        u.line(at + "z!z@z JOIN #c").line(at + "a!a@a PRIVMSG #c :two").line(":irc.test BATCH -h");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:59:59.999Z 3"));
        u.line(":irc.test BATCH +h chathistory #c");
        u.line(at + "z!z@z JOIN #c");
        CHECK(u.last.events.empty());
        u.line(at + "a!a@a PRIVMSG #c :two");
        CHECK(u.last.events.empty());
        u.line(at + "a!a@a PRIVMSG #c :three");
        CHECK(u.only<ev::Said>());
        u.line(":irc.test BATCH -h");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T09:00:00.000Z 3"));   // nothing but that time: on
        u.line("@draft/chathistory-end :irc.test BATCH +h chathistory #c");
        for (const char* s : {"x", "y", "z"}) u.line("@batch=h;time=2027-01-15T09:00:01.000Z :a!a@a PRIVMSG #c :" + std::string{s});
        u.line(":irc.test BATCH -h");
        CHECK(u.last.send.empty() && u.only<ev::OldLines>()->said == 6);   // a full page, but the server has no more
    }
    {   // cut off halfway, with something said meanwhile: on from there, not from what was said
        Table u;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=200");
        CHECK(u.sent_like("CHATHISTORY TARGETS") && u.last.send.back().line.ends_with(" 200"));   // channels count too
        u.line(":irc.test BATCH +t draft/chathistory-targets").line(":irc.test BATCH -t");
        CHECK(u.net.last_seen() == u.now);
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :before");
        u.line(":irc.test BATCH +h chathistory #c").line(":irc.test BATCH -h");
        u.take(u.net.closed(u.now));
        const auto then = u.now;
        u.now += 1h;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=200");
        CHECK(u.net.last_seen() == then);   // who wrote isn't known yet
        u.line(":me!m@m JOIN #c");
        CHECK(u.net.catching_up(u.id("#c")));
        u.take(u.net.older(u.id("#c"), u.now, u.now));   // its answer couldn't be told from the other
        CHECK(u.last.send.empty() && u.only<ev::OldLines>()->count == -1);
        u.line("@time=2027-01-15T09:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.take(u.net.closed(u.now));
        CHECK(u.net.last_seen() == then);
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=200");
        u.line(":me!m@m JOIN #c");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:00:00.000Z 200"));
        u.line(":irc.test BATCH +h chathistory #c").line(":irc.test BATCH -h");
        CHECK(!u.net.catching_up(u.id("#c")));
        u.take(u.net.older(u.id("#c"), u.now, u.now));
        CHECK(u.sent_like("CHATHISTORY BEFORE #c"));
    }
    {   // cut off before the first lines of a new channel came: all since what was said is wanted, not the last 100
        Table u;
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=200");
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.take(u.net.closed(u.now));
        u.connect("message-tags server-time batch draft/chathistory", "CHATHISTORY=200");
        u.line(":me!m@m JOIN #c");
        CHECK(u.sent("CHATHISTORY AFTER #c timestamp=2027-01-15T08:00:00.000Z 200"));
    }
    const auto from_before = [](Table& u) {   // scrollback until 08:00, and we were on until then
        const auto at = *parse_time("2027-01-15T08:00:00.000Z");
        u.net.last_seen(at);
        u.net.newest_line([at](std::string_view, std::string_view) { return at; });
    };
    {   // ZNC with the playback module: only what was missed, of whom there's something
        Table u;
        from_before(u);
        u.connect("batch server-time znc.in/playback");
        CHECK(u.sent("PRIVMSG *playback :List *"));
        u.line(":*playback!znc@znc.in PRIVMSG me :pal 1800000000.00 1800003600.25");
        CHECK(u.sent("PRIVMSG *playback :Play pal 1800000000.000"));
        CHECK(u.last.events.empty());
        u.line(":*playback!znc@znc.in PRIVMSG me :old 1700000000.00 1700003600.25");
        CHECK(u.last.send.empty() && u.last.events.empty());
        u.now += 1s;
        u.take(u.net.tick(u.now));
        const auto ping = "nx" + std::to_string(u.now.time_since_epoch().count());
        CHECK(u.sent("PING " + ping) && u.net.last_seen() < u.now);
        u.line(":irc.znc.in PONG irc.znc.in " + ping);
        CHECK(u.net.last_seen() == u.now);   // no more to come
        u.now += 1min;
        u.join("#c", "me");
        CHECK(u.sent("PRIVMSG *playback :Play #c 1800000000.000"));
        u.line(":znc.in BATCH +x znc.in/playback #c").line(":znc.in BATCH -x");   // its own, left empty
        CHECK(u.net.catching_up(u.id("#c")));
        u.line(":znc.in BATCH +x znc.in/playback #c");
        u.line("@batch=x;time=2027-01-15T08:10:00.000Z :a!a@a PRIVMSG #c :missed");
        CHECK(u.only<ev::Said>());
        u.line(":znc.in BATCH -x");
        CHECK(u.only<ev::OldLines>()->said == 1 && !u.net.catching_up(u.id("#c")));
        CHECK(u.net.last_seen() == u.now);
    }
    {   // and without: it sends all it has, again and again
        Table u;
        from_before(u);
        u.connect("batch server-time");
        u.join("#c", "me");
        CHECK(!u.sent_like("playback") && !u.sent_like("CHATHISTORY"));
        const auto all = [&] {
            std::size_t shown = 0;
            u.line(":znc.in BATCH +x znc.in/playback #c");
            const auto from = *parse_time("2027-01-15T07:50:00.000Z");
            for (int i = 0; i < 1400; ++i) {
                u.line("@batch=x;time=" + format_time(from + i * 1s) + " :a!a@a PRIVMSG #c :" + std::to_string(i));
                shown += u.events<ev::Said>().size();
            }
            u.line(":znc.in BATCH -x");
            return shown;
        };
        CHECK(all() == 799);   // after 08:00
        CHECK(all() == 0);
    }
    {   // where there's CHATHISTORY it's not needed
        Table u;
        u.connect("batch server-time message-tags draft/chathistory znc.in/playback");
        CHECK(u.sent_like("CHATHISTORY TARGETS") && !u.sent_like("*playback") && !u.net.has("znc.in/playback"));
    }
    {   // several lines in one message are one of the page
        Table u;
        u.connect("message-tags server-time batch draft/chathistory draft/multiline", "CHATHISTORY=1");
        u.join("#c", "me");
        u.line("@time=2027-01-15T08:00:00.000Z :a!a@a PRIVMSG #c :live");
        u.line(":me!m@m PART #c");
        u.line(":me!m@m JOIN #c");
        u.line(":irc.test BATCH +h chathistory #c");
        u.line("@batch=h;time=2027-01-15T09:00:00.000Z;msgid=m1 :a!a@a BATCH +m draft/multiline #c");
        u.line("@batch=m :a!a@a PRIVMSG #c :one");
        u.line("@batch=m :a!a@a PRIVMSG #c :two");
        u.line("@batch=h :a!a@a BATCH -m");
        CHECK(u.only<ev::Said>()->text == "one\ntwo");
        u.line(":irc.test BATCH -h");
        CHECK(u.sent("CHATHISTORY AFTER #c msgid=m1 1"));
    }
    {   // they write before the server tells who wrote while we were away
        Table u;
        u.connect("message-tags server-time batch draft/chathistory");
        u.line("@time=2027-01-15T08:00:00.000Z :pal!p@p PRIVMSG me :before");
        u.take(u.net.closed(u.now));
        u.now += 1h;
        u.connect("message-tags server-time batch draft/chathistory");
        u.line("@time=2027-01-15T09:00:00.000Z :pal!p@p PRIVMSG me :now");
        u.line("CHATHISTORY TARGETS pal 2027-01-15T08:30:00.000Z");
        CHECK(u.sent("CHATHISTORY AFTER pal timestamp=2027-01-15T08:00:00.000Z 100"));
    }
}

/// What we send without showing it doesn't show itself when it comes back.
static void secrets() {
    auto s = Table::basics();
    s.multiline = true;
    Table t{s};
    t.connect("message-tags echo-message batch draft/multiline");
    t.type("", "/id hunter2");
    CHECK(t.sent_like("PRIVMSG NickServ :IDENTIFY hunter2"));
    t.line(":me!m@m PRIVMSG NickServ :IDENTIFY hunter2");
    CHECK(t.last.events.empty() && !t.net.buffer("NickServ"));
    t.line(":me!m@m PRIVMSG NickServ :HELP");   // from our other client
    CHECK(t.only<ev::Said>() && t.net.buffer("NickServ"));

    // the key goes on being known, also when the server hides it
    t.type("", "/join #k hunter2");
    t.join("#k", "me");
    t.line(":irc.test 324 me #k +kn *");
    CHECK(t.net.buffer("#k")->key == "hunter2");

    t.type("#k", "a\r\nb\r\nc");
    CHECK(t.sent_like("BATCH +") && t.sent_like("PRIVMSG #k :a") && t.sent_like("PRIVMSG #k :b") && t.sent_like("PRIVMSG #k :c"));
}

static void split() {
    Table t;
    t.connect("batch");
    t.join("#a", "me x y");
    t.join("#b", "me x");
    t.line(":irc.test BATCH +s netsplit hub.test leaf.test");
    t.line("@batch=s :x!x@x QUIT :hub.test leaf.test");
    t.line("@batch=s :y!y@y QUIT :hub.test leaf.test");
    CHECK(t.last.events.empty() && t.net.buffer("#a")->members.size() == 1);
    t.line(":irc.test BATCH -s");
    const auto splits = t.events<ev::Split>();
    CHECK(splits.size() == 2 && std::get<ev::Split>(splits[0]->what).nicks.size() == 2);
    t.line(":irc.test BATCH +j netjoin hub.test leaf.test");
    t.line("@batch=j :x!x@x JOIN #a");
    t.line(":irc.test BATCH -j");
    CHECK(t.only<ev::Split>()->over && t.net.buffer("#a")->members.size() == 2);
}

static void order() {
    Table t;
    t.connect("", "PREFIX=(ohv)@%+ CHANMODES=beIq,k,l,imnpst MODES=2");
    t.join("#c", "@me alice @bob +carol");
    t.line(":alice!~al@pc.dorm.example.org PRIVMSG #c :hi");
    t.type("#c", "/op a b c");
    CHECK(t.sent("MODE #c +oo a b") && t.sent("MODE #c +o c"));
    t.type("#c", "/ban alice");
    CHECK(t.sent("MODE #c +b *!*@pc.dorm.example.org"));
    t.type("#c", "/ban alice 2");
    CHECK(t.sent("MODE #c +b *!*al@*.dorm.example.org"));
    t.type("#c", "/ban *!*@bad.host");
    CHECK(t.sent("MODE #c +b *!*@bad.host"));
    t.type("#c", "/kickban alice go away");
    CHECK(t.sent("MODE #c +b *!*@pc.dorm.example.org") && t.sent("KICK #c alice :go away"));
    t.type("#c", "/quiet alice");
    CHECK(t.sent("MODE #c +q *!*@pc.dorm.example.org"));
    t.type("#c", "/mdeop");
    CHECK(t.last.send.size() == 1 && t.sent("MODE #c -o bob"));
    t.type("#c", "/mkick");
    CHECK(t.last.send.size() == 3);
    t.type("#c", "/mode +m");
    CHECK(t.sent("MODE #c +m"));
    t.line(":irc.test 367 me #c *!*@bad.host alice 1700000000");
    CHECK(t.only<ev::MaskRow>()->mode == 'b' && t.only<ev::MaskRow>()->by == "alice");

    t.type("#c", "/join #d,#c key");
    CHECK(t.sent("JOIN #d") && t.only<ev::BufferOpened>());
    t.line(":me!m@m JOIN #d");
    t.line(":bob!b@b NOTICE me :in the same breath");   // no word from the UI yet
    CHECK(t.where<ev::Said>() == t.id("#d"));
    t.type("#c", "/part see you");
    CHECK(t.sent("PART #c :see you"));
    t.take(t.net.close(t.id("#c"), t.now));
    CHECK(t.sent("PART #c") && !t.net.buffer("#c") && t.only<ev::BufferClosed>());
    t.line(":bob!b@b PRIVMSG #c :still here?");
    CHECK(t.last.events.empty());
    t.line(":me!m@m PART #c");
    CHECK(t.last.events.empty() && !t.net.person("bob"));
    t.type("", "/quit so long");
    CHECK(t.last.hang_up && t.last.hang_up->last == "QUIT :so long" && t.last.hang_up->why.empty());
}

static void rules() {
    Rules r;
    r.ignores = {{"spam*!*@*", Rules::priv | Rules::channel, false}, {"spambutok!*@*", Rules::priv, true}};
    r.words = {"nexchat"};
    r.not_from = {"bot*"};
    r.friends = {"alice", "bob"};
    Table t{Table::basics(), r};
    t.connect("", "MONITOR=100");
    CHECK(t.sent("MONITOR + alice,bob"));
    t.line(":irc.test 730 me :alice!a@a,bob!b@b");
    CHECK(t.events<ev::Online>().size() == 2);
    t.line(":irc.test 730 me :alice!a@a");
    CHECK(t.last.events.empty());
    t.line(":irc.test 731 me :alice");
    CHECK(!t.only<ev::Online>()->online);

    t.join("#c", "me");
    t.line(":spammer!s@s PRIVMSG me :buy");
    CHECK(t.last.events.empty() && !t.net.buffer("spammer"));
    t.line(":spambutok!s@s PRIVMSG me :hi");
    CHECK(t.net.buffer("spambutok"));
    t.line(":x!x@x PRIVMSG #c :I use NexChat.");
    CHECK(t.only<ev::Said>()->mention);
    t.line(":botty!x@x PRIVMSG #c :nexchat 1.0");
    CHECK(!t.only<ev::Said>()->mention);

    int answers = 0;
    for (int i = 0; i < 20; ++i) {
        t.line(":x!x@x PRIVMSG me :\x01VERSION\x01");
        answers += static_cast<int>(t.last.send.size());
    }
    CHECK(answers == 5);
    t.now += 31s;
    t.line(":x!x@x PRIVMSG me :\x01PING 12 3\x01");
    CHECK(t.sent("NOTICE x :\x01PING 12 3\x01"));
    t.line(":x!x@x NOTICE me :\x01VERSION other\x01");
    CHECK(t.last.send.empty() && t.only<ev::Ctcp>()->reply);

    // someone who's ignored: no tab from history, and nothing about what they delete
    t.line(":irc.test BATCH +q chathistory spammer");
    t.line("@batch=q :spammer!s@s PRIVMSG me :buy");
    CHECK(t.last.events.empty() && !t.net.buffer("spammer"));
    t.line(":irc.test BATCH -q");
    t.line(":spammer!s@s REDACT #c x1 :oops");
    CHECK(t.last.events.empty());

    // /notify while we're on
    auto more = r;
    more.friends = {"bob", "carol"};
    t.net.rules(std::make_shared<const Rules>(more));
    t.take(t.net.tick(t.now += 1s));
    CHECK(t.sent("MONITOR - alice") && t.sent("MONITOR + bob,carol"));
    t.take(t.net.tick(t.now += 1s));
    CHECK(!t.sent_like("MONITOR"));

    const auto minute = [](Table& u) { for (int i = 0; i < 4; ++i) if (u.take(u.net.tick(u.now += 20s)); u.sent_like("ISON")) return true; return false; };
    Table u{Table::basics(), r};   // no MONITOR: ask now and then
    u.connect();
    CHECK(u.sent("ISON :alice bob"));
    u.line(":irc.test 303 me :alice");
    CHECK(u.only<ev::Online>()->online);
    u.line(":irc.test 303 me :zed");   // someone typed /ison zed
    CHECK(!u.only<ev::Online>() && u.only<ev::ServerSays>());
    CHECK(minute(u));
    u.line(":irc.test 303 me :");
    CHECK(!u.only<ev::Online>()->online);

    // more than fit in one line: nobody's gone until all the answers are in
    Rules many;
    for (int i = 0; i < 60; ++i) many.friends.push_back("somebody" + std::to_string(i));
    Table v{Table::basics(), many};
    v.connect();
    CHECK(std::ranges::count_if(v.last.send, [](const auto& o) { return o.line.starts_with("ISON"); }) == 2);
    v.line(":irc.test 303 me :somebody0");
    v.line(":irc.test 303 me :somebody59");
    CHECK(v.only<ev::Online>()->online && minute(v));
    v.line(":irc.test 303 me :somebody0");
    CHECK(v.last.events.empty());
    v.line(":irc.test 303 me :");
    CHECK(!v.only<ev::Online>()->online);
}

static void timers() {
    auto s = Table::basics();
    s.identify = "PRIVMSG NickServ :IDENTIFY pw";
    s.channels = {{"#c", ""}};
    Table t{s};
    t.connect();
    CHECK(t.sent("PRIVMSG NickServ :IDENTIFY pw") && !t.sent_like("JOIN"));
    t.take(t.net.tick(t.now += 1s));
    CHECK(!t.sent_like("JOIN"));
    t.line(":irc.test 900 me me!m@m me :You are now logged in");
    CHECK(t.sent("JOIN #c") && t.net.account() == "me");
    t.take(t.net.tick(t.now += 10s));
    CHECK(!t.sent_like("JOIN"));

    for (int i = 0; i < 20; ++i) t.take(t.net.tick(t.now += 1s));
    CHECK(t.sent_like("PING nx"));
    const auto ping = t.last.send[0].line.substr(5);
    t.now += 150ms;
    t.line(":irc.test PONG irc.test " + ping);
    CHECK(t.only<ev::Lag>() && t.only<ev::Lag>()->lag == 150ms);
    t.line("PING :irc.test");
    CHECK(t.sent("PONG irc.test") && t.last.send[0].lane == nx::net::Lane::urgent);

    // asleep for an hour isn't a dead server; two minutes of silence is
    t.take(t.net.tick(t.now += 1h));
    CHECK(!t.last.hang_up && t.sent_like("PING nx"));
    for (int i = 0; i < 121 && !t.last.hang_up; ++i) t.take(t.net.tick(t.now += 1s));
    CHECK(t.last.hang_up && !t.last.hang_up->why.empty());
}

static void regaining() {
    // connected as me_, because someone has me
    const auto second = [](Table& t, std::string_view features, std::string_view server = "irc.test") {
        const auto from = ":" + std::string{server};
        t.take(t.net.opened({}, t.now));
        t.line(from + " CAP * LS :").line(from + " 433 * me :Nickname is already in use");
        CHECK(t.sent("NICK me_"));
        t.line(from + " 001 me_ :Welcome");
        if (!features.empty()) t.line(from + " 005 me_ " + std::string{features} + " :are supported");
        t.line(from + " 422 me_ :No MOTD");
    };
    {   // MONITOR tells
        Table t;
        second(t, "MONITOR=100");
        CHECK(t.sent("MONITOR + me") && !t.sent_like("NICK"));
        t.line(":irc.test 730 me_ :me!x@x");
        CHECK(t.last.send.empty() && t.last.events.empty());
        t.line(":irc.test 731 me_ :me");
        CHECK(t.sent("NICK me") && t.last.events.empty());
        t.line(":irc.test 731 me_ :me");
        CHECK(t.last.send.empty());          // one is on its way
        t.line(":me_!m@m NICK me");
        CHECK(t.net.nick() == "me" && t.sent("MONITOR - me"));
        t.line(":irc.test 731 me :me");
        CHECK(t.last.send.empty());
    }
    {   // someone was faster, again and again: a few tries, further and further apart
        Table t;
        second(t, "MONITOR=100");
        int tries = 0;
        for (int i = 0; i < 20'000; ++i) {
            t.line(":irc.test 731 me_ :me");
            if (t.sent("NICK me")) {
                ++tries;
                t.line(":irc.test 433 me_ me :Nickname is already in use");
                CHECK(t.last.events.empty());
            }
            t.take(t.net.tick(t.now += 1s));
            if (t.sent("NICK me")) {
                ++tries;
                t.line(":irc.test 433 me_ me :Nickname is already in use");
            }
        }
        CHECK(tries == 6);
    }
    {   // no MONITOR: ISON, now and then
        Table t;
        second(t, "");
        CHECK(t.sent("ISON me"));
        t.line(":irc.test 303 me_ :me");
        CHECK(t.last.send.empty() && t.last.events.empty());
        for (int i = 0; i < 61 && !t.sent("ISON me"); ++i) t.take(t.net.tick(t.now += 1s));
        CHECK(t.sent("ISON me"));
        t.line(":irc.test 303 me_ :");
        CHECK(t.sent("NICK me"));
    }
    {   // seen leaving, or taking another
        Table t;
        second(t, "");
        t.line(":me_!m@m JOIN #c").line(":irc.test 353 me_ = #c :me_ me").line(":irc.test 366 me_ #c :End");
        t.line(":me!x@x QUIT :bye");
        CHECK(t.sent("NICK me"));
        Table u;
        second(u, "");
        u.line(":me!x@x NICK other");
        CHECK(u.sent("NICK me"));
    }
    {   // another one was chosen since
        Table t;
        second(t, "MONITOR=100");
        t.type("", "/nick zed");
        CHECK(t.sent("NICK zed") && t.sent("MONITOR - me"));
        t.line(":me_!m@m NICK zed").line(":irc.test 731 zed :me");
        CHECK(t.last.send.empty());
    }
    {   // a bouncer's nick is the bouncer's
        Table t;
        second(t, "BOUNCER_NETID=1");
        CHECK(!t.sent_like("ISON"));
        t.line(":me!x@x QUIT :bye");
        CHECK(!t.sent_like("NICK"));
        Table z;
        second(z, "", "irc.znc.in");
        CHECK(!z.sent_like("ISON"));
    }
    Table t;   // the first was free: nothing to watch
    t.connect("", "MONITOR=100");
    CHECK(!t.sent_like("MONITOR"));
}

/// QuakeNet's Q: asked for a challenge, answered, and the channels after that.
static void quakenet() {
    auto s = Table::basics();
    s.q_account = "MooKing";
    s.q_password = "00000000001234";
    s.channels = {{"#c", ""}};
    s.join_delay = 5s;
    Table t{s};
    t.connect();
    CHECK(t.sent("PRIVMSG Q@CServe.quakenet.org :CHALLENGE") && !t.sent("JOIN #c"));
    const std::string challenge = " NOTICE me :CHALLENGE 12345678901234567890123456789012 HMAC-MD5 HMAC-SHA-1 HMAC-SHA-256 LEGACY-MD5";
    t.line(":Q!Q@elsewhere.test" + challenge);
    CHECK(!t.sent_like("CHALLENGEAUTH"));
    t.line(":Q!TheQBot@CServe.quakenet.org" + challenge);
    CHECK(t.sent("PRIVMSG Q@CServe.quakenet.org :CHALLENGEAUTH MooKing f6eced34321a69c270472d06c50e959c48e9fd323b2c5d3194f44b50a118a7ea HMAC-SHA-256"));
    t.take(t.net.tick(t.now += 6s));
    CHECK(t.sent("JOIN #c"));
}

/// Whatever a server sends, what we know stays in one piece.
static void noise() {
    std::mt19937 random{7};
    const auto pick = [&](const std::vector<std::string>& from) { return from[random() % from.size()]; };
    const std::vector<std::string> nicks{"me", "alice", "bob", "Al[ce", "al{ce", "irc.test", ""};
    const std::vector<std::string> places{"#a", "#b", "me", "alice", "@#a", "#", "*", ""};
    const std::vector<std::string> commands{
        "JOIN", "PART", "QUIT", "KICK", "NICK", "MODE", "TOPIC", "PRIVMSG", "NOTICE", "TAGMSG", "REDACT", "RENAME",
        "BATCH", "AWAY", "ACCOUNT", "CHGHOST", "SETNAME", "INVITE", "MARKREAD", "CHATHISTORY", "FAIL", "PING", "PONG",
        "001", "005", "303", "315", "322", "324", "332", "333", "352", "353", "354", "366", "367", "376", "401", "404",
        "473", "728", "730", "731", "760", "761", "766", "774", "421", "METADATA", "CAP", "ERROR"};
    const std::vector<std::string> words{"+o", "-ov+k", "me", "alice", "bob", "+x", "-x", "+y", "-y", "chathistory", "netsplit",
        "netjoin", "metadata", "display-name", "draft/multiline", "labeled-response", "#a", "#b", "@alice +bob me", "timestamp=2027-01-15T08:00:00.000Z",
        "152", "PREFIX=(ov)@+", "CASEMAPPING=ascii", "CASEMAPPING=rfc1459", "\x01" "ACTION x\x01", "\x01", "TARGETS", ""};
    const std::vector<std::string> tags{"", "", "@batch=x ", "@batch=y ", "@msgid=m1 ", "@label=nx1 ", "@+typing=active ",
        "@+draft/reply=m1;+draft/react=x ", "@time=2027-01-15T08:00:00.000Z;batch=x "};
    const std::vector<std::string> typed{"hi", "/join #a", "/part", "/cycle", "/react alice x", "/reply alice x", "/msg alice x",
        "/mkick", "/mop", "/ban alice", "/close", "/nick bob", "/away", "/delete", "/query alice", "/flushq", "/topic x", "a\nb"};

    auto s = Table::basics();
    s.multiline = s.rejoin_kicked = true;
    for (int round = 0; round < 20; ++round) {
        Table t{s};
        t.connect(round % 2 ? "message-tags batch labeled-response echo-message draft/multiline draft/chathistory draft/message-redaction" : "");
        for (int i = 0; i < 3000; ++i) {
            if (random() % 8 == 0) {
                const auto& all = t.net.buffers();
                auto it = all.begin();
                std::advance(it, random() % all.size());
                t.take(t.net.input(it->first, pick(typed), t.now));
            } else if (random() % 1000 == 0) {
                t.take(t.net.closed(t.now));
                t.connect();
            } else {
                auto l = pick(tags) + ":" + pick(nicks) + "!u@h " + pick(commands) + " " + pick(places);
                for (auto n = random() % 4; n; --n) l += " " + pick(words);
                t.line(l + (random() % 2 ? " :" + pick(words) : ""));
            }
            t.take(t.net.tick(t.now += 10ms));

            std::map<std::string, int> seen;
            for (const auto& [id, b] : t.net.buffers()) {
                CHECK(b.id == id && !b.name.empty() == (id != BufferId::server));
                // two names can become one (CASEMAPPING); there's still one to find
                if (id != BufferId::server) CHECK(t.net.buffer(b.name));
                for (const auto& [name, modes] : b.members) ++seen[name];
                CHECK(std::ranges::is_sorted(b.recent, {}, &Recent::when));
            }
            for (const auto& [name, count] : seen) {
                const auto* p = t.net.person(name);
                CHECK(p && p->channels == count);
            }
            if (failures > 20) return;
        }
    }
}

static void bouncers() {
    using Kind = Bouncer::Kind;
    const std::string soju_caps = "batch message-tags server-time soju.im/bouncer-networks soju.im/bouncer-networks-notify soju.im/search";
    {   // soju: its list, changes to it, and the network we're on
        Table t;
        t.connect(soju_caps, "BOUNCER_NETID=1");
        CHECK(t.net.bouncer().kind == Kind::soju && t.net.bouncer().bound == "1" && !t.net.bouncer().known);
        CHECK(t.sent("BOUNCER LISTNETWORKS"));
        t.line(":soju BATCH +l soju.im/bouncer-networks");
        t.line("@batch=l :soju BOUNCER NETWORK 1 name=Libera\\sChat;host=irc.libera.chat;port=6697;nickname=me;state=connected");
        t.line("@batch=l :soju BOUNCER NETWORK 2 name=bad\\nD=evil;host=irc.oftc.net;tls=0;state=disconnected;error=no\\:way");
        CHECK(t.events<ev::BouncerChanged>().empty());
        t.line(":soju BATCH -l");
        const auto& b = t.net.bouncer();
        CHECK(t.only<ev::BouncerChanged>() && b.known && b.networks.size() == 2);
        CHECK(b.networks[0].name == "Libera Chat" && b.networks[0].port == 6697 && b.networks[0].tls && b.networks[0].nick == "me");
        CHECK(b.networks[1].name == "bad D=evil" && !b.networks[1].tls && b.networks[1].error == "no;way");
        CHECK(b.find("libera chat") == &b.networks[0] && b.find("2") == &b.networks[1] && !b.find("3"));

        t.line(":soju BOUNCER NETWORK 1 state=disconnected;error=timed\\sout");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text.starts_with("soju lost Libera Chat: timed out."));
        t.line(":soju BOUNCER NETWORK 1 state=connected");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text == "soju is back on Libera Chat." && b.networks[0].error.empty());
        t.line(":soju BOUNCER NETWORK 2 *");
        CHECK(b.networks.size() == 1);

        // a list says what's gone, too
        t.line(":soju BATCH +m soju.im/bouncer-networks").line("@batch=m :soju BOUNCER NETWORK 7 name=new").line(":soju BATCH -m");
        CHECK(b.networks.size() == 1 && b.networks[0].id == "7");

        t.type("", "/bouncer add OFTC irc.oftc.net:6667 bob");
        CHECK(t.sent("BOUNCER ADDNETWORK name=OFTC;host=irc.oftc.net;port=6667;tls=0;nickname=bob"));
        t.type("", "/bouncer add OFTC irc.oftc.net");
        CHECK(t.sent("BOUNCER ADDNETWORK name=OFTC;host=irc.oftc.net;port=6697;tls=1"));
        t.line(":soju FAIL BOUNCER INVALID_ATTRIBUTE ADDNETWORK * name :already there");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text == "The bouncer said no: already there");
        t.type("", "/bouncer del NEW");
        CHECK(t.sent("BOUNCER DELNETWORK 7"));
        t.type("", "/bouncer del what");
        CHECK(t.last.send.empty() && t.only<ev::Told>());
        t.type("", "/bouncer list");
        CHECK(t.events<ev::Told>().size() == 2 && t.sent("BOUNCER LISTNETWORKS"));
        t.type("", "/bouncer set remote on");
        CHECK(t.last.unhandled.size() == 1 && t.last.unhandled[0].args == "set remote on");
        t.type("", "/bouncer add x");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text.starts_with("Usage: /bouncer"));

        // its history: one answer to each place, in order
        t.type("", "/bouncer search #a,bob two words; more");
        CHECK(t.sent("SEARCH in=#a;text=two\\swords\\:\\smore;limit=100") && t.sent("SEARCH in=bob;text=two\\swords\\:\\smore;limit=100"));
        t.line(":soju BATCH +s soju.im/search");
        t.line("@batch=s;time=2026-01-31T12:30:59.120Z :al!a@h PRIVMSG #a :\x01" "ACTION says two words\x01");
        CHECK(t.only<ev::Found>() && t.only<ev::Found>()->place == "#a" && t.only<ev::Found>()->text == "says two words" &&
              t.only<ev::Found>()->kind == ev::Said::Kind::action && format_time(t.events<ev::Found>()[0]->when).starts_with("2026-01-31"));
        CHECK(!t.net.buffer("#a"));
        t.line(":soju BATCH -s");
        CHECK(t.last.events.empty());
        t.line(":soju FAIL SEARCH INTERNAL_ERROR :broken");
        CHECK(t.only<ev::SearchEnd>() && t.only<ev::SearchEnd>()->hits == 1 && t.only<ev::SearchEnd>()->trouble == "bob: broken");

        t.take(t.net.closed(t.now));
        CHECK(t.only<ev::BouncerChanged>() && t.net.bouncer().kind == Kind::none);
    }
    {   // ZNC: known by its name, driven by talking to it
        Table t;
        t.take(t.net.opened({}, t.now));
        t.line(":irc.znc.in CAP me LS :batch").line(":irc.test 001 me :Welcome").line(":irc.test 422 me :No MOTD");
        CHECK(t.net.bouncer().kind == Kind::znc && t.sent("PRIVMSG *status :ListNetworks"));
        t.line(":me!m@m PRIVMSG *status :ListNetworks");   // echo-message
        CHECK(t.last.events.empty() && !t.net.buffer("*status"));
        const auto status = [&](std::string_view text) { t.line(":*status!znc@znc.in PRIVMSG me :" + std::string{text}); };
        for (const char* row : {"+---------+-------+", "| Network | On IRC | IRC Server | IRC User | Channels |", "+---------+-------+",
                                "| ergo | Yes | irc.ergo.test | bob!b@h | 3 |", "| oftc | No |"})
            status(row);
        CHECK(t.net.bouncer().networks.empty() && t.last.events.empty());
        status("+---------+-------+");
        const auto& b = t.net.bouncer();
        CHECK(b.known && b.networks.size() == 2 && b.networks[0].host == "irc.ergo.test" && b.networks[0].nick == "bob" &&
              b.networks[0].state == "connected" && b.networks[1].state == "disconnected");
        CHECK(!t.net.buffer("*status"));
        t.type("", "/bouncer add libera irc.libera.chat:6697");
        CHECK(t.sent("PRIVMSG *controlpanel :AddNetwork me libera") && t.sent("PRIVMSG *controlpanel :AddServer me libera irc.libera.chat +6697"));
        const auto panel = [&](std::string_view text) { t.line(":*controlpanel!znc@znc.in PRIVMSG me :" + std::string{text}); };
        panel("Network libera added.");
        CHECK(t.last.events.empty());
        panel("Error: no such thing");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text == "ZNC said no: no such thing" && t.sent("PRIVMSG *status :ListNetworks"));
        status("You have no networks");
        CHECK(b.networks.empty());
        status("hello");   // typed to it by hand: a line like any
        CHECK(t.net.buffer("*status"));
    }
    {   // a network that does it by itself
        Table t;
        t.connect("draft/persistence");
        CHECK(t.net.bouncer().kind == Kind::persist && t.sent("PERSISTENCE GET"));
        t.line(":irc.test FAIL PERSISTENCE ACCOUNT_REQUIRED :An account is required");
        CHECK(t.last.events.empty());
        t.type("", "/bouncer on");
        CHECK(t.sent("PERSISTENCE SET ON"));
        t.line(":irc.test PERSISTENCE STATUS ON ON");
        CHECK(t.only<ev::Told>() && t.net.bouncer().stays == true);
        t.type("", "/bouncer");
        CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text.starts_with("You stay online"));
        auto s = Table::basics();
        s.stay_online = true;
        Table u{s};
        u.connect("draft/persistence");
        CHECK(u.sent("PERSISTENCE SET ON"));
    }
    Table t;
    t.connect();
    CHECK(t.net.bouncer().kind == Kind::none);
    t.type("", "/bouncer add a b");
    CHECK(t.only<ev::Told>() && t.only<ev::Told>()->text == "Not connected to a bouncer.");
    const auto a = parse_bouncer_address("[2001:db8::1]:+6667 nick");
    CHECK(a && a->host == "2001:db8::1" && a->port == 6667 && a->tls && a->nick == "nick");
    CHECK(!parse_bouncer_address("") && !parse_bouncer_address("a:0") && !parse_bouncer_address("a:x") && parse_bouncer_address("a -notls")->port == 6667);
}

int main() {
    helpers();
    encodings();
    bouncers();
    joining();
    casemapping();
    talking();
    echo();
    answers();
    metadata();
    modern();
    history();
    secrets();
    split();
    order();
    rules();
    timers();
    regaining();
    quakenet();
    noise();
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
