// SPDX-License-Identifier: MIT
// Link previews: a picture someone linked to, fetched when it's asked for and
// never by itself.
#include <algorithm>
#include <cstdlib>
#include <list>
#include <memory>
#include <mutex>

#include "../../fe-core/image/decode.h"
#include "../../fe-core/image/decode.hpp"
#include "../../net/fetch.hpp"
#include "shell.hpp"

using namespace nx;

namespace {

struct Picture { int w = 0, h = 0; std::unique_ptr<unsigned char, void (*)(void*)> rgb{nullptr, &std::free}; std::string trouble; };

constexpr std::string_view not_a_picture = "not an image", unreadable = "can't show this kind of image";
using File = std::shared_ptr<const std::string>;

/// The last few that came, newest first: going back to one, a closer look and
/// saving don't ask its site again. In memory only.
class Kept {
public:
    File find(const std::string& url) {
        const std::scoped_lock lock{mutex_};
        const auto at = std::ranges::find(files_, url, &Entry::first);
        if (at == files_.end()) return nullptr;
        files_.splice(files_.begin(), files_, at);
        return at->second;
    }
    void add(const std::string& url, File file) {
        const std::scoped_lock lock{mutex_};
        std::erase_if(files_, [&](const Entry& e) { return e.first == url; });
        files_.emplace_front(url, std::move(file));
        std::size_t all = 0;
        std::erase_if(files_, [&](const Entry& e) { return (all += e.second->size()) > most; });
    }
private:
    using Entry = std::pair<std::string, File>;
    static constexpr std::size_t most = 64 * 1024 * 1024;
    std::mutex       mutex_;
    std::list<Entry> files_;
};
Kept& kept() {
    static Kept k;
    return k;
}

/// The file at `url`; none: why.
File file(const std::string& url, const net::FetchOptions& options, std::string& trouble) {
    if (auto had = kept().find(url)) return had;
    auto got = net::fetch(url, options);
    if (!got) trouble = got.error();
    else if (got->status != 200) trouble = "the site said no";
    else if (!got->type.starts_with("image/")) trouble = not_a_picture;
    if (!trouble.empty()) return nullptr;
    auto came = std::make_shared<const std::string>(std::move(got->body));
    kept().add(url, came);
    return came;
}

Picture picture(const std::string& url, const net::FetchOptions& options, int max_w, int max_h) {
    Picture p;
    const auto body = file(url, options, p.trouble);
    if (!body) return p;
    p.rgb.reset(nx_image_decode(body->data(), body->size(), max_w, max_h, &p.w, &p.h));
    if (!p.rgb) p.trouble = unreadable;
    return p;
}

net::FetchOptions options_for(const std::string& link) {
    net::FetchOptions options{.most = 32 * 1024 * 1024,         // moving ones are big
                              .patience = std::chrono::seconds{30},
                              .local = std::getenv("NEXCHAT_HTTPGET_ALLOW_LOCAL") != nullptr};   // tests/tui-preview.py, gui-smoke.sh
    if (const auto parsed = net::parse_url(link)) options.proxy = store::make_proxy(app::shell().core->prefs.conf(), parsed->host);
    return options;
}

}  // namespace

void nx::media::fetch(const std::string& url, const Limits& limits, std::function<void(Picture, std::string trouble)> done) {
    app::shell().ask(app::Core::Work{[=, options = options_for(url), done = std::move(done)]() -> std::function<void()> {
        std::string trouble;
        const auto body = file(url, options, trouble);
        const auto p = std::make_shared<Picture>();
        if (body) {
            if (auto read = decode({reinterpret_cast<const std::uint8_t*>(body->data()), body->size()}, limits)) *p = std::move(*read);
            else trouble = unreadable;
        }
        return [=] {
            done(std::move(*p), trouble);
            app::shell().news = true;
        };
    }});
}

bool nx::media::for_browser(std::string_view trouble) { return trouble == not_a_picture || trouble == unreadable; }

std::function<bool(const std::string&)> nx::media::saver(const std::string& url) {
    return [file = kept().find(url)](const std::string& path) {
        return file && store::write_file(std::filesystem::path{std::u8string{path.begin(), path.end()}}, *file).has_value();
    };
}

extern "C" {

int nx_core_url_is_image(const char* url) {
    auto name = irc::fold(url ? url : "", irc::CaseMapping::ascii);
    if (!name.starts_with("http://") && !name.starts_with("https://")) return 0;
    name.resize(std::min(name.find_first_of("?#"), name.size()));
    return std::ranges::any_of(std::array{".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp"}, [&](const char* end) { return name.ends_with(end); });
}

void nx_core_image_fetch(const char* url, int max_w, int max_h, nx_image_done done, void* ud) {
    const std::string link = url ? url : "";
    const auto options = options_for(link);
    max_w = std::max(max_w, 1), max_h = std::max(max_h, 1);
    app::shell().ask(app::Core::Work{[=]() -> std::function<void()> {
        const auto p = std::make_shared<Picture>(picture(link, options, max_w, max_h));
        return [=] { done(ud, p->w, p->h, p->rgb.get(), p->trouble.empty() ? nullptr : p->trouble.c_str()); };
    }});
}

}  // extern "C"
