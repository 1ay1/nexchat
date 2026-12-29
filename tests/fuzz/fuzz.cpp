// SPDX-License-Identifier: MIT
// What strangers send, made up by libFuzzer: tests/fuzz/run.sh builds one
// program per target and runs them.
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

namespace {
[[noreturn]] void wrong() { std::abort(); }
}  // namespace

#if defined FUZZ_IRC
#include "../../src/irc/isupport.hpp"
#include "../../src/irc/message.hpp"
static void run(std::string_view s) {
    const auto m = nx::irc::parse(s);
    if (!m) return;
    std::string all;
    for (const auto p : m->params()) all += p;
    // what can be sent again is one line, and says the same
    const auto again = nx::irc::compose(m->command, m->params());
    if (!again) return;
    if (again->find_first_of("\r\n") != again->npos) wrong();
    const auto back = nx::irc::parse(*again);
    if (!back || back->params().size() != m->params().size()) wrong();
    for (std::size_t i = 0; i < m->params().size(); ++i)
        if (back->param(i) != m->param(i)) wrong();
}

#elif defined FUZZ_CLIENT
#include "../../src/client/network.hpp"
using namespace nx::client;
static void run(std::string_view s) {
    Settings settings;
    settings.login.nicks = {"me", "me_"};
    settings.login.user = "me";
    settings.login.realname = "Me";
    settings.multiline = settings.typing = true;
    Network net{std::move(settings), std::make_shared<const Rules>()};
    Time now{std::chrono::seconds{1'800'000'000}};
    const auto check = [](const Step& step) {
        for (const auto& o : step.send)
            if (o.line.find_first_of(std::string_view{"\r\n\0", 3}) != o.line.npos) wrong();
    };
    check(net.opened({}, now));
    // half of the runs begin past the greeting
    if (!s.empty() && (s.front() & 1)) {
        for (const char* l : {":irc.test CAP * LS :message-tags batch labeled-response echo-message server-time account-tag extended-join multi-prefix "
                              "draft/multiline=max-bytes=400,max-lines=30 draft/chathistory draft/metadata-2 draft/read-marker draft/message-redaction "
                              "znc.in/playback soju.im/bouncer-networks soju.im/search away-notify chghost setname invite-notify",
                              ":irc.test CAP * ACK :message-tags batch labeled-response echo-message server-time account-tag extended-join multi-prefix "
                              "draft/multiline draft/chathistory draft/metadata-2 draft/read-marker draft/message-redaction soju.im/bouncer-networks soju.im/search "
                              "away-notify chghost setname invite-notify",
                              ":irc.test 001 me :Welcome",
                              ":irc.test 005 me PREFIX=(qaohv)~&@%+ CHANMODES=beI,k,l,imnpst CHANTYPES=# STATUSMSG=@+ WHOX MONITOR=100 CHATHISTORY=50 :are supported",
                              ":irc.test 422 me :No MOTD", ":me!~me@home JOIN #c", ":irc.test 353 me = #c :me @alice +bob", ":irc.test 366 me #c :End"})
            check(net.line(l, now));
    }
    if (!s.empty()) s.remove_prefix(1);
    while (!s.empty()) {
        const auto line = s.substr(0, s.find('\n'));
        s.remove_prefix(std::min(line.size() + 1, s.size()));
        now += std::chrono::milliseconds{700};
        if (line.starts_with('>')) check(net.input(BufferId::server, line.substr(1), now));   // typed here
        else check(net.line(line, now));
    }
}

#elif defined FUZZ_SCRAM
#include "../../src/irc/scram.hpp"
static void run(std::string_view s) {
    using namespace nx::irc;
    const auto cut = s.find('\n');
    Scram scram{s.size() & 1 ? ScramHash::sha256 : ScramHash::sha1, "me", "pw", "abc"};
    const auto challenge = std::string{s.substr(0, cut)};
    // the cost of a login is what a server asks for: a fuzzer has no time for that
    if (const auto i = challenge.find("i="); i != challenge.npos && std::atoi(challenge.c_str() + i + 2) > 5000) return;
    (void)scram.answer(challenge);
    if (cut != s.npos && scram.verify(s.substr(cut + 1))) wrong();   // it would have to know the password
    if (const auto plain = unbase64(s); plain && unbase64(base64(*plain)) != *plain) wrong();
    (void)challenge_answer("me", "pw", s);
}

#elif defined FUZZ_DBUS
#include "../../src/dbus/wire.hpp"
static void run(std::string_view s) {
    using namespace nx::dbus;
    if (s.size() >= 16) (void)message_size(s.substr(0, 16));
    const auto m = read_message(s);
    if (!m) return;
    // what was understood can be said again, and is understood the same
    const auto again = write_message(*m);
    if (!again) return;
    const auto back = read_message(*again);
    if (!back || back->signature() != m->signature()) wrong();
}

#elif defined FUZZ_DCC
#include "../../src/dcc/request.hpp"
static void run(std::string_view s) {
    using namespace nx::dcc;
    const auto name = safe_name(s);
    if (name.empty() || name == "." || name == ".." || name.find_first_of(std::string_view{"/\0", 2}) != name.npos) wrong();
    const auto r = parse_request(s);
    if (r && !parse_request(write_request(*r).substr(4))) wrong();   // after "DCC "
    (void)read_address(s);
}

#elif defined FUZZ_IMAGE
#include "../../src/fe-core/image/decode.h"
static void run(std::string_view s) {
    int w = 0, h = 0;
    unsigned char* rgb = nx_image_decode(s.data(), s.size(), 64, 48, &w, &h);
    if (rgb && (w < 1 || h < 1 || w > 64 || h > 48)) wrong();
    std::free(rgb);
}
#endif

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    run({reinterpret_cast<const char*>(data), size});
    return 0;
}
