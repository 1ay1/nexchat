// SPDX-License-Identifier: MIT
// Link previews: a picture someone linked to, fetched when it's asked for and
// never by itself.
#include <algorithm>
#include <cstdlib>
#include <memory>

#include "../../fe-core/image/decode.h"
#include "../../net/fetch.hpp"
#include "shell.hpp"

using namespace nx;

namespace {

struct Picture { int w = 0, h = 0; std::unique_ptr<unsigned char, void (*)(void*)> rgb{nullptr, &std::free}; std::string trouble; };

Picture picture(const std::string& url, const net::FetchOptions& options, int max_w, int max_h) {
    Picture p;
    const auto got = net::fetch(url, options);
    if (!got) p.trouble = got.error();
    else if (got->status != 200) p.trouble = "the site said no";
    else if (!got->type.starts_with("image/")) p.trouble = "not an image";
    if (!p.trouble.empty()) return p;
    p.rgb.reset(nx_image_decode(got->body.data(), got->body.size(), max_w, max_h, &p.w, &p.h));
    if (!p.rgb) p.trouble = "can't show this kind of image";
    return p;
}

}  // namespace

extern "C" {

int nx_core_url_is_image(const char* url) {
    auto name = irc::fold(url ? url : "", irc::CaseMapping::ascii);
    if (!name.starts_with("http://") && !name.starts_with("https://")) return 0;
    name.resize(std::min(name.find_first_of("?#"), name.size()));
    return std::ranges::any_of(std::array{".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp"}, [&](const char* end) { return name.ends_with(end); });
}

void nx_core_image_fetch(const char* url, int max_w, int max_h, nx_image_done done, void* ud) {
    const auto& prefs = app::shell().core->prefs;
    const std::string link = url ? url : "";
    net::FetchOptions options{.local = std::getenv("NEXCHAT_HTTPGET_ALLOW_LOCAL") != nullptr};   // tests/tui-preview.py
    if (const auto parsed = net::parse_url(link)) options.proxy = store::make_proxy(prefs.conf(), parsed->host);
    max_w = std::max(max_w, 1), max_h = std::max(max_h, 1);
    app::shell().ask(app::Core::Work{[=]() -> std::function<void()> {
        const auto p = std::make_shared<Picture>(picture(link, options, max_w, max_h));
        return [=] { done(ud, p->w, p->h, p->rgb.get(), p->trouble.empty() ? nullptr : p->trouble.c_str()); };
    }});
}

}  // extern "C"
