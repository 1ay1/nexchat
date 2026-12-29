// SPDX-License-Identifier: MIT
#pragma once
// nx::bouncer — what answers at an address, and which bouncers this computer
// has. Both wait for the network or for programs: not for the UI's thread.

#include <string>
#include <vector>

#include "soju.hpp"

namespace nx::bouncer {

struct Where {
    std::string host;
    int         port = 6697;
    bool        tls = true;
    bool        trust = false;    ///< whatever its certificate is
    std::string user, password;
};

struct Probed {
    std::string kind;             ///< the login works: "soju", "znc", "persist", "plain"
    std::string error;
    std::string seen;             ///< what it said it is before any login, or ""
    std::string cert_why;         ///< why its certificate can't be trusted, or ""
    bool        need_trust = false;   ///< so it didn't get the password
};
[[nodiscard]] Probed probe(const Where& at);

struct Found {
    struct Answering { std::string kind; int port; bool tls; };
    bool        soju = false, znc = false;   ///< installed
    std::string soju_version;
    std::string soju_failed;                 ///< why the system's soju service doesn't run, if it should
    std::vector<Answering> answering;        ///< on this computer, without our own
};
[[nodiscard]] Found detect(const Soju& ours);

}  // namespace nx::bouncer
