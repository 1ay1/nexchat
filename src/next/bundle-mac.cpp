// SPDX-License-Identifier: MIT
// nexchat.app brings its own OpenSSL, which looks for its things where
// Homebrew has them: say where they are. For the window and the terminal.
#include <cstdlib>
#include <filesystem>
#include <string>

#include <Security/Security.h>

#include "../irc/scram.hpp"
#include "options.hpp"

namespace nx::next {
namespace {

/// The certificates the system trusts, as Safari does: a Mac without Homebrew
/// has no file of them, and no server could be verified.
std::string system_roots() {
    std::string pem;
    CFArrayRef roots = nullptr;
    if (SecTrustCopyAnchorCertificates(&roots) != errSecSuccess || !roots) return pem;
    for (CFIndex i = 0; i < CFArrayGetCount(roots); ++i) {
        const auto cert = static_cast<SecCertificateRef>(const_cast<void*>(CFArrayGetValueAtIndex(roots, i)));
        const CFDataRef der = SecCertificateCopyData(cert);
        if (!der) continue;
        const auto text = irc::base64({reinterpret_cast<const char*>(CFDataGetBytePtr(der)), static_cast<std::size_t>(CFDataGetLength(der))});
        CFRelease(der);
        pem += "-----BEGIN CERTIFICATE-----\n";
        for (std::size_t at = 0; at < text.size(); at += 64) pem.append(text, at, 64).append("\n");
        pem += "-----END CERTIFICATE-----\n";
    }
    CFRelease(roots);
    return pem;
}

}  // namespace

void bundle_setup() {
    const auto resources = plugin::bundle_resources();
    if (resources.empty()) return;
    ::setenv("OPENSSL_MODULES", (resources / "lib/ossl-modules").c_str(), 0);   // FiSH's Blowfish is in one
    if (std::getenv("SSL_CERT_FILE")) return;
    const auto pem = system_roots();
    if (pem.empty()) return;
    const char *cache = std::getenv("XDG_CACHE_HOME"), *home = std::getenv("HOME");
    const auto dir = (cache && *cache ? std::filesystem::path{cache} : std::filesystem::path{home ? home : "."} / ".cache") / "nexchat";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (store::write_file(dir / "roots.pem", pem)) ::setenv("SSL_CERT_FILE", (dir / "roots.pem").c_str(), 1);
}

}  // namespace nx::next
