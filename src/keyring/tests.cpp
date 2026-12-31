// SPDX-License-Identifier: MIT
#include "keyring.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fake.hpp"

using namespace nx;

static int failures = 0;
#define CHECK(x) ((x) ? void() : (void)(++failures, std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x)))

/// In and out again; `person` is there to unlock it.
static void there_and_back() {
    const std::string a = keyring::new_id(), b = keyring::new_id(), none = keyring::new_id();
    CHECK(a.size() == 32 && a != b);
    const std::string odd = "p\xc3\xa4ss = \"w\\ord\" ";
    const auto kept = keyring::keep(std::vector<keyring::Secret>{{a, "nexchat: A", "one"}, {b, "nexchat: B", odd}}, {});
    if (!kept) std::fprintf(stderr, "%s\n", kept.error().c_str());
    CHECK(kept);
    const std::vector<std::string> all{a, b, none};
    auto found = keyring::find(all, {});
    CHECK(found && found->size() == 2 && found->at(a) == "one" && found->at(b) == odd);
    CHECK(keyring::keep(std::vector<keyring::Secret>{{a, "nexchat: A", "two"}}, {}));   // in its place
    found = keyring::find(all, {});
    CHECK(found && found->size() == 2 && found->at(a) == "two");
    keyring::forget(all, {});
    found = keyring::find(all, {});
    CHECK(found && found->empty());
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "real") == 0) {   // tests/keyring.sh: the bus and the keyring are its
        there_and_back();
        return failures != 0;
    }
    const std::vector<keyring::Secret> one{{keyring::new_id(), "nexchat: Net", "sesame"}};
    const std::vector<std::string> its_id{one[0].id};

    ::setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nowhere", 1);
    CHECK(!keyring::find(its_id, {}) && !keyring::keep(one, {}));

    FakeKeyring fake;
    if (!fake.there()) return std::puts("no dbus-daemon: skipped"), failures ? 1 : 77;
    ::setenv("DBUS_SESSION_BUS_ADDRESS", fake.address.c_str(), 1);
    there_and_back();
    CHECK(fake.asked == 0);

    fake.none_yet = true;                                       // no keyring was ever made
    const auto first = keyring::keep(one, {});
    if (!first) std::fprintf(stderr, "%s\n", first.error().c_str());
    CHECK(first && fake.asked == 1);
    if (!fake.items().contains(one[0].id)) return 1;
    CHECK(fake.items().at(one[0].id).label == "nexchat: Net" && fake.items().at(one[0].id).text == "sesame");

    fake.locked = true, fake.refuses = true;
    const auto no = keyring::find(its_id, {});
    CHECK(!no && no.error() == "the keyring stayed locked" && !keyring::keep(one, {}) && fake.asked == 3);
    std::stop_source stopped;
    stopped.request_stop();
    CHECK(!keyring::find(its_id, stopped.get_token()));
    fake.refuses = false;
    const auto yes = keyring::find(its_id, {});
    CHECK(yes && yes->at(one[0].id) == "sesame" && fake.asked == 4);

    fake.loses = true;                                          // it says yes and has nothing
    CHECK(!keyring::keep(std::vector<keyring::Secret>{{keyring::new_id(), "x", "x"}}, {}));
    if (failures) std::fprintf(stderr, "%d failed\n", failures);
    return failures != 0;
}
