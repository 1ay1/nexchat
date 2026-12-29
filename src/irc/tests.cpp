// SPDX-License-Identifier: MIT
// The protocol layer, as plain calls: no socket, no clock.

#include <cstdio>
#include <cstdlib>
#include <random>

#include "isupport.hpp"
#include "login.hpp"

using namespace nx::irc;
using namespace std::string_literals;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

static void messages() {
    const auto m = parse("@time=x;a=b\\:c\\s;a=last;flag :alice!~a@host PRIVMSG #c  :hi : there \r\n");
    CHECK(m);
    CHECK(m->tags.get("time") == "x" && m->tags.get("a") == "last");
    CHECK(m->tags.get("flag") == "" && !m->tags.get("tim"));
    CHECK(m->source.nick == "alice" && m->source.user == "~a" && m->source.host == "host");
    CHECK(m->is("privmsg") && !m->is("PRIVMS") && m->numeric == 0);
    CHECK(m->params().size() == 2 && m->param(0) == "#c" && m->last() == "hi : there ");
    CHECK(m->param(9).empty());

    CHECK(parse(":irc.test 005 me A=1 :ok")->numeric == 5);
    CHECK(parse(":irc.test 005 me")->source.is_server());
    CHECK(parse("PING")->params().empty() && parse("PING ")->params().empty());
    CHECK(parse("TOPIC #c :")->params().size() == 2);
    CHECK(parse("").error() == ParseError::empty && parse(" \r\n").error() == ParseError::empty);
    CHECK(parse("@a=b").error() == ParseError::no_command && parse(":src ").error() == ParseError::no_command);
    CHECK(parse("12 x").error() == ParseError::bad_command);

    const auto many = parse("X 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16");
    CHECK(many->params().size() == 15 && many->last() == "15 16");

    CHECK(unescape_tag("a\\\\b\\r\\n\\q\\") == "a\\b\r\nq");
    CHECK(unescape_tag(escape_tag("; \\\r\n x")) == "; \\\r\n x");

    CHECK(compose("PRIVMSG", {"#c", "hi there"}) == "PRIVMSG #c :hi there");
    CHECK(compose("PRIVMSG", {"#c", ":)"}) == "PRIVMSG #c ::)");
    CHECK(compose("PRIVMSG", {"#c", "hi"}) == "PRIVMSG #c :hi" && compose("PART", {"#c"}) == "PART #c");
    CHECK(compose("TOPIC", {"#c", ""}) == "TOPIC #c :");
    CHECK(compose("JOIN", {"#c"}) == "JOIN #c");
    CHECK(compose("PRIVMSG", {"#c", "a\r\nQUIT"}).error() == ComposeError::control_char);
    CHECK(compose("PRIVMSG", {"#c", "a\0b"s}).error() == ComposeError::control_char);
    CHECK(compose("PRIVMSG", {"#c d", "x"}).error() == ComposeError::bad_middle);
    CHECK(compose("QUIT x", {}).error() == ComposeError::bad_command);
    CHECK(compose("A", {std::string(508, 'x')}) && !compose("A", {std::string(509, 'x')}));
}

static void features() {
    ISupport is;
    CHECK(is.same("Nick[a]^", "nICK{A}~") && is.is_channel("&local") && !is.is_channel("bob"));
    is.apply(*parse(":s 005 me CASEMAPPING=ascii CHANTYPES=# PREFIX=(qov)~@+ CHANMODES=beI,k,l,mnt "
                    "NETWORK=My\\x20Net MODES :are supported by this server"));
    CHECK(!is.same("[", "{") && is.same("A", "a") && !is.is_channel("&local"));
    CHECK(is.get("NETWORK") == "My Net" && is.prefix_symbols() == "~@+");
    CHECK(is.number("MODES", 3) == 3 && is.number("NICKLEN", 9) == 9);

    const auto args = std::to_array<std::string_view>({"alice", "*!*@x", "5", "key"});
    const auto modes = is.parse_modes("+obl-lk+n", args);
    CHECK((modes == std::vector<ModeChange>{{true, 'o', "alice"}, {true, 'b', "*!*@x"}, {true, 'l', "5"},
                                            {false, 'l', ""}, {false, 'k', "key"}, {true, 'n', ""}}));
    CHECK(is.parse_modes("+o", {}).front().arg.empty());

    is.apply(*parse(":s 005 me -CHANTYPES -CASEMAPPING PREFIX= :are supported"));
    CHECK(is.is_channel("&local") && is.same("[", "{") && is.prefix_modes().empty());
    is.apply(*parse(":s 005 me CASEMAPPING=rfc1459-strict :are supported"));
    CHECK(is.same("[", "{") && !is.same("^", "~"));
}

// RFC 7677, section 3
constexpr auto rfc_nonce = "rOprNGfwEbeRWgbNEkqO";
constexpr auto rfc_challenge = "r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096";
constexpr auto rfc_answer = "c=biws,r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
                            "p=dHzbZapWIk4jUhN+Ute9ytag9zjfMHgsqmmiz7AndVQ=";
constexpr auto rfc_final = "v=6rriTRBi23WpRR/wtup+mMhUZUn/dB5nLTJRsjl95G4=";

static void scram() {
    CHECK(challenge_answer("MooKing", "00000000001234", "12345678901234567890123456789012") ==
          "f6eced34321a69c270472d06c50e959c48e9fd323b2c5d3194f44b50a118a7ea HMAC-SHA-256");
    Scram s{ScramHash::sha256, "user", "pencil", rfc_nonce};
    CHECK(s.first() == "n,,n=user,r="s + rfc_nonce);
    CHECK(!s.verify(rfc_final));   // nothing to check it against yet
    CHECK(s.answer(rfc_challenge) == rfc_answer);
    CHECK(!s.verify("v=AAAA") && !s.verified());
    CHECK(s.verify(rfc_final) && s.verified());

    // RFC 5802, section 5
    Scram one{ScramHash::sha1, "user", "pencil", "fyko+d2lbbFgONRv9qkxdawL"};
    CHECK(one.answer("r=fyko+d2lbbFgONRv9qkxdawL3rfcNHYJY1ZVvWVs7j,s=QSXCR+Q6sek8bf92,i=4096")
          == "c=biws,r=fyko+d2lbbFgONRv9qkxdawL3rfcNHYJY1ZVvWVs7j,p=v0X8v3Bz2T0CJGbJQyF0X+HI4Ts=");
    CHECK(one.verify("v=rmF9pqV8S7suAoZWja4dJRkFsKQ="));
    // no RFC has one: worked out with Python's hashlib
    Scram big{ScramHash::sha512, "user", "pencil", rfc_nonce};
    CHECK(big.answer("r=rOprNGfwEbeRWgbNEkqOxyz,s=MDEyMzQ1Njc4OWFiY2RlZg==,i=4096")
          == "c=biws,r=rOprNGfwEbeRWgbNEkqOxyz,p=JrTy0+YI1Rc0DMqVMTXyc4rIbhsgrFnjBJ4kmZasr6uk17iixS3SE5bOvcmF3EpG"
             "03BBdsN55Q/GVqpA0EvQRw==");
    CHECK(big.verify("v=NumTHr7C2iLZc2RzkcheozJTEdBA9qowMjzq2vrZIJi0k8OTRdK+WLkXPKyZzPzlyn5rb2R/7von+JZKp1OKkg=="));

    CHECK((Scram{ScramHash::sha1, "a=b,c", "", "N"}.first()) == "n,,n=a=3Db=2Cc,r=N");
    for (const auto bad : {"", "r=other,s=AAAA,i=1", "r=N,s=AAAA,i=1", "r=N1,s=!,i=1", "r=N1,s=AAAA,i=0",
                           "r=N1,s=AAAA,i=1x", "r=N1,s=AAAA,i=2000000000", "r=N1,s=AAAA"})
        CHECK(!(Scram{ScramHash::sha256, "u", "p", "N"}.answer(bad)));
    CHECK(unbase64("aGk=") == "hi" && !unbase64("aGk") && !unbase64("a=k=") && !unbase64("===="));
}

// A login and everything it said
struct Run {
    Login login;
    std::vector<std::string> sent;
    std::vector<LoginEvent> events;

    explicit Run(LoginConfig c) : login(std::move(c)) { take(login.start()); }
    void take(LoginStep s) {
        sent.append_range(s.send);
        events.append_range(s.events);
    }
    Run& in(std::string_view line) {
        sent.clear();
        events.clear();
        take(login.on(*parse(line)));
        return *this;
    }
    [[nodiscard]] bool says(std::vector<std::string> lines) const { return sent == lines; }
    template <class E> [[nodiscard]] const E* got() const {
        for (const auto& e : events)
            if (const auto* x = std::get_if<E>(&e)) return x;
        return nullptr;
    }
};

static LoginConfig config() {
    LoginConfig c;
    c.nicks = {"me", "me2"};
    c.user = "u";
    c.realname = "Real Name";
    c.tls = c.tls_verified = true;
    c.caps = {"server-time", "batch", "echo-message"};
    return c;
}
static LoginConfig with_password() {
    auto c = config();
    c.sasl = LoginConfig::Sasl::password;
    c.account = "user";
    c.password = "pencil";
    c.nonce = rfc_nonce;
    return c;
}

static void login_caps() {
    Run r{config()};
    CHECK(r.says({"CAP LS 302", "NICK me", "USER u 0 * :Real Name"}));
    CHECK(r.in("CAP * LS * :server-time unknown").says({}));
    CHECK(r.in("CAP * LS :batch sasl=PLAIN").says({"CAP REQ :server-time batch"}));
    CHECK(r.in("PING :abc").says({"PONG abc"}));
    // refused together: each on its own
    CHECK(r.in("CAP me NAK :server-time batch").says({"CAP REQ :server-time"}));
    CHECK(r.in("CAP me ACK :server-time ").says({"CAP REQ :batch"}));
    CHECK(r.in("CAP me NAK :batch").says({"CAP END"}));
    CHECK(r.login.has("server-time") && !r.login.has("batch"));
    CHECK(r.in(":s 001 Me :Welcome").got<event::Welcome>()->nick == "Me" && r.login.registered());
    // and once online
    CHECK(r.in("CAP me NEW :echo-message").says({"CAP REQ :echo-message"}));
    CHECK(r.in("CAP me ACK :echo-message").says({}) && r.login.has("echo-message"));
    CHECK(r.in("CAP me DEL :echo-message").got<event::CapsChanged>() && !r.login.has("echo-message"));

    // a server without CAP
    Run old{config()};
    CHECK(old.in(":s 421 me CAP :Unknown command").says({}));
    CHECK(old.in(":s 001 me :Welcome").got<event::Welcome>());

    // more than one line of them
    auto c = config();
    c.caps.clear();
    std::string offer = "CAP * LS :";
    for (char x = 'a'; x < 'g'; ++x) offer += c.caps.emplace_back(100, x) + ' ';
    Run big{c};
    CHECK(big.in(offer).sent.size() == 1 && big.sent[0].size() < 510);
}

static void login_nicks() {
    Run r{config()};
    CHECK(r.in(":s 433 * me :in use").says({"NICK me2"}));
    CHECK(r.in(":s 433 * me2 :in use").says({"NICK me_"}));
    CHECK(r.in(":s 433 * me_ :in use").says({"NICK me1"}));
    for (int i = 0; i < 8; ++i) r.in(":s 433 * x :in use");
    CHECK(r.in(":s 433 * x :in use").got<event::Refused>() || r.sent.empty());
    CHECK(r.in(":s 001 me :late").events.empty());

    Run bad{config()};
    bad.in(":s 432 * me :Erroneous nick");
    CHECK(bad.in(":s 432 * me2 :Erroneous nick").got<event::Refused>()->why == "Erroneous nick");

    auto c = config();
    c.nicks = {"me\r\nQUIT"};
    CHECK(Run{c}.got<event::Refused>());
}

static void login_sasl() {
    // SCRAM first, when the server has it
    Run r{with_password()};
    CHECK(r.in("CAP * LS :sasl=PLAIN,SCRAM-SHA-256").says({"CAP REQ :sasl"}));
    CHECK(r.in("CAP me ACK :sasl").says({"AUTHENTICATE SCRAM-SHA-256"}));
    CHECK(r.in("AUTHENTICATE +").says({"AUTHENTICATE " + base64("n,,n=user,r="s + rfc_nonce)}));
    CHECK(r.in("AUTHENTICATE " + base64(rfc_challenge)).says({"AUTHENTICATE " + base64(rfc_answer)}));
    CHECK(r.in("AUTHENTICATE " + base64(rfc_final)).says({"AUTHENTICATE +"}));
    CHECK(r.in(":s 903 me :ok").says({"CAP END"}) && r.got<event::LoggedIn>());

    // "you're in" without the proof
    Run fake{with_password()};
    fake.in("CAP * LS :sasl=SCRAM-SHA-256").in("CAP me ACK :sasl").in("AUTHENTICATE +");
    CHECK(fake.in(":s 903 me :ok").got<event::Refused>());
    Run wrong{with_password()};
    wrong.in("CAP * LS :sasl=SCRAM-SHA-256").in("CAP me ACK :sasl").in("AUTHENTICATE +");
    wrong.in("AUTHENTICATE " + base64(rfc_challenge));
    CHECK(wrong.in("AUTHENTICATE " + base64("v=" + base64(std::string(32, 'x')))).got<event::Refused>());

    // a wrong password is not a reason to send it in the clear
    Run no{with_password()};
    no.in("CAP * LS :sasl=PLAIN,SCRAM-SHA-256").in("CAP me ACK :sasl").in("AUTHENTICATE +");
    no.in(":s 908 me PLAIN :are available");
    CHECK(no.in(":s 904 me :failed").says({"CAP END"}) && no.got<event::SaslFailed>()->why == "failed");
    CHECK(no.in(":s 906 me :aborted").events.empty());

    // the list was wrong: 908 says what there is
    Run other{with_password()};
    other.in("CAP * LS :sasl=SCRAM-SHA-256").in("CAP me ACK :sasl").in(":s 908 me PLAIN :are available");
    CHECK(other.in(":s 904 me :no such").says({"AUTHENTICATE PLAIN"}));
    CHECK(other.in("AUTHENTICATE +").says({"AUTHENTICATE " + base64("user\0user\0pencil"s)}));
    CHECK(other.in(":s 902 me :locked").says({"CAP END"}));

    // the strongest there is, or the one asked for
    auto c = with_password();
    const auto offer = "CAP * LS :sasl=PLAIN,SCRAM-SHA-1,SCRAM-SHA-256,SCRAM-SHA-512";
    CHECK(Run{c}.in(offer).in("CAP me ACK :sasl").says({"AUTHENTICATE SCRAM-SHA-512"}));
    c.mechanism = "SCRAM-SHA-1";
    CHECK(Run{c}.in(offer).in("CAP me ACK :sasl").says({"AUTHENTICATE SCRAM-SHA-1"}));
    CHECK(Run{c}.in("CAP * LS :sasl").in("CAP me ACK :sasl").says({"AUTHENTICATE SCRAM-SHA-1"}));
    CHECK(Run{c}.in("CAP * LS :sasl=PLAIN").says({"CAP END"}));

    // PLAIN needs TLS
    c = with_password();
    c.tls = false;
    CHECK(Run{c}.in("CAP * LS :sasl=PLAIN").says({"CAP END"}));
    c.sasl_required = true;
    CHECK(Run{c}.in("CAP * LS :sasl=PLAIN").got<event::Refused>());
    CHECK(Run{c}.in(":s 001 me :Welcome").got<event::Refused>());

    // exactly 400 bytes of base64: an empty piece ends it
    c = with_password();
    c.account = "";
    c.password = std::string(298, 'p');
    Run full{c};
    full.in("CAP * LS :sasl=PLAIN").in("CAP me ACK :sasl").in("AUTHENTICATE +");
    CHECK(full.sent.size() == 2 && full.sent[0].size() == 13 + 400 && full.sent[1] == "AUTHENTICATE +");

    c = config();
    c.sasl = LoginConfig::Sasl::external;
    Run ext{c};
    ext.in("CAP * LS :sasl=EXTERNAL").in("CAP me ACK :sasl");
    CHECK(ext.says({"AUTHENTICATE EXTERNAL"}) && ext.in("AUTHENTICATE +").says({"AUTHENTICATE +"}));
}

static void login_sts() {
    auto c = config();
    CHECK(Run{c}.in("CAP * LS :sts=duration=60,port=6697").got<event::StsPolicy>()->seconds == 60);
    c.tls_verified = false;
    CHECK(!Run{c}.in("CAP * LS :sts=duration=60").got<event::StsPolicy>());
    c.tls = false;
    Run r{c};
    CHECK(r.in("CAP * LS :sts=port=6697,duration=60 batch").got<event::StsUpgrade>()->port == 6697);
    CHECK(r.sent.empty() && r.in("PING :x").sent.empty());
    CHECK(!Run{c}.in("CAP * LS :sts=duration=60").got<event::StsUpgrade>());
}

// Whatever a server sends: no crash, and nothing that isn't one line
static void noise() {
    std::mt19937 rng{1};
    const auto words = std::to_array<std::string_view>(
        {"CAP", "AUTHENTICATE", "*", "LS", "ACK", "NAK", "NEW", "DEL", ":", "+", "sasl", "sasl=PLAIN", "sts=port=",
         "batch", "001", "005", "433", "432", "903", "904", "908", "me", "PREFIX=(", "PREFIX=)(", "PREFIX=(ov)@",
         "CHANMODES=,,", "-", "=", "@", "@a=\\", " ", "\\x", "\\x4", "dj1h", "cj0=", "\r"});
    for (int round = 0; round < 20'000; ++round) {
        Login login{with_password()};
        ISupport is;
        (void)login.start();
        for (int l = 0; l < 6; ++l) {
            std::string line;
            for (auto n = rng() % 8; n--;) {
                if (rng() % 8 == 0) line += static_cast<char>(rng());
                else line += words[rng() % words.size()];
                if (rng() % 5) line += ' ';
            }
            const auto m = parse(line);
            if (!m) continue;
            is.apply(*m);
            (void)is.parse_modes(m->param(1), m->params());
            for (const auto& s : login.on(*m).send)
                CHECK(s.size() <= 510 && s.find_first_of("\r\n") == s.npos);
        }
    }
}

int main() {
    messages();
    features();
    scram();
    login_caps();
    login_nicks();
    login_sasl();
    login_sts();
    noise();
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
