// SPDX-License-Identifier: MIT
// Window > Plugins and Scripts: what's loaded, and loading more
// (fe-core/bridge.h's nx_core_plugin_*).
#include <cstring>

#include "host.hpp"

using namespace nx;
using plugin::host;

namespace {

std::string file_of(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }

void run(std::string_view verb, std::string_view path) {
    auto& s = app::shell();
    const auto tab = s.front ? *s.front : s.tabs.empty() ? client::Tab{} : s.tabs.begin()->first;
    s.input(tab, "/" + std::string{verb} + " \"" + std::string{path} + "\"");
}

}  // namespace

extern "C" {

int nx_core_plugin_count(void) { return static_cast<int>(host().plugins().size() + host().scripts().size()); }

void nx_core_plugin_get(int i, nx_plugin* out) {
    static std::string file;
    *out = {"", "", "", "", ""};
    const auto give = [&](const auto& x) {
        file = file_of(x.path);
        *out = {x.name.c_str(), x.version.c_str(), file.c_str(), x.desc.c_str(), x.path.c_str()};
    };
    for (const auto& p : host().plugins())
        if (i-- == 0) return give(*p);
    for (const auto& s : host().scripts())
        if (i-- == 0) return give(s);
}

int nx_core_plugin_unload(const char* name, const char* path) {
    for (const auto& s : host().scripts())
        if (s.path == (path ? path : "")) return run("UNLOAD", s.path), 0;   // its language's plugin does it
    return !host().unload(name ? name : "");
}

void nx_core_plugin_load(const char* path, int reload) {
    if (path && *path) run(reload ? "RELOAD" : "LOAD", path);
}

char* nx_core_addons_dir(void) { return ::strdup((app::shell().core->dir + "/addons").c_str()); }

}  // extern "C"
