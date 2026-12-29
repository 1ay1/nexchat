// SPDX-License-Identifier: MIT
#include "host.hpp"

#include <algorithm>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <poll.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace nx::plugin {
namespace {

using app::shell;
using client::NetId, client::Tab, client::BufferId;
using Kind = Hook::Kind;

bool same(std::string_view a, std::string_view b) { return irc::same_name(a, b, irc::CaseMapping::ascii); }

#ifdef _WIN32
constexpr std::string_view suffix = ".dll";
void* open_library(const std::string& path, std::string& why) {
    // what it needs is in bin, with nexchat.exe, or next to it. Whole paths with '\' only
    std::error_code none;
    auto file = std::filesystem::absolute(std::filesystem::path{std::u8string{path.begin(), path.end()}}, none);
    void* lib = reinterpret_cast<void*>(::LoadLibraryExW(file.make_preferred().c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
    if (!lib) why = path + ": " + std::system_category().message(static_cast<int>(::GetLastError()));
    return lib;
}
void* symbol(void* lib, const char* name) { return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(lib), name)); }
void  close_library(void* lib) { ::FreeLibrary(static_cast<HMODULE>(lib)); }
#else
#ifdef __APPLE__
constexpr std::string_view suffix = ".dylib";
#else
constexpr std::string_view suffix = ".so";
#endif
// Global: what a script engine is linked with is for its own modules, too.
void* open_library(const std::string& path, std::string& why) {
    void* lib = ::dlopen(path.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!lib) why = ::dlerror();
    return lib;
}
void* symbol(void* lib, const char* name) { return ::dlsym(lib, name); }
void  close_library(void* lib) { ::dlclose(lib); }
#endif

template <class F> F* function(void* lib, std::string name) {
    if (auto* f = symbol(lib, name.c_str())) return reinterpret_cast<F*>(f);
    return reinterpret_cast<F*>(symbol(lib, ("x" + name.substr(3)).c_str()));   // XChat's name for it
}

std::string file_of(std::string_view path) { return std::string{path.substr(path.find_last_of("/\\") + 1)}; }

/// Where a plugin is when nothing says otherwise.
Tab front() {
    const auto& s = shell();
    if (s.front && s.tabs.contains(*s.front)) return *s.front;
    return s.tabs.empty() ? Tab{} : s.tabs.begin()->first;
}

}  // namespace

// ── words ───────────────────────────────────────────────────────────────

Words::Words(std::string_view line, bool quotes) : line_(line) {
    std::ranges::fill(word, +none_);
    std::ranges::fill(eol, +none_);
    words_.reserve(line_.size() + most + 1);   // it stays where it is
    std::size_t at = 0;
    for (int n = 1; n < most && at < line_.size(); ++n) {
        eol[n] = line_.data() + at;
        word[n] = words_.data() + words_.size();
        bool in_quotes = false;
        for (; at < line_.size() && (in_quotes || line_[at] != ' '); ++at) {
            if (quotes && line_[at] == '"') {
                if (at + 1 < line_.size() && line_[at + 1] == '"') ++at;   // "" is one that's meant
                else {
                    in_quotes = !in_quotes;
                    continue;
                }
            }
            words_ += line_[at];
        }
        words_ += '\0';
        if (at < line_.size()) ++at;
        while (quotes && at < line_.size() && line_[at] == ' ') ++at;
    }
}

Words::Words(std::string_view name, const std::vector<std::string>& args) {
    std::ranges::fill(word, +none_);
    std::ranges::fill(eol, +none_);
    std::size_t room = name.size() + 1;
    for (const auto& a : args) room += a.size() + 1;
    words_.reserve(room);
    const auto add = [&](std::size_t n, std::string_view s) {
        word[n] = words_.data() + words_.size();
        words_ += s;
        words_ += '\0';
    };
    add(0, name);
    for (std::size_t i = 0; i < args.size() && i + 1 < most; ++i) add(i + 1, args[i]);
}

// ── asking them ─────────────────────────────────────────────────────────

Host& host() {
    static Host h;
    return h;
}

template <class Call> bool Host::ask(Kind kind, std::string_view name, Tab tab, Call call) {
    if (depth_ > 40) return kind == Kind::command;   // one that runs itself stops here
    ++depth_;
    bool eaten = false;
    for (auto& h : hooks_) {
        if (h.dead || h.kind != kind || !same(h.name, name)) continue;
        h.plugin->context = tab;
        const int answer = call(h);
        eaten |= (answer & HEXCHAT_EAT_HEXCHAT) != 0;
        if (answer & HEXCHAT_EAT_PLUGIN) break;
    }
    if (--depth_ == 0) settle();
    return eaten;
}

/// No plugin's code is running any more.
void Host::settle() {
    sweep();
    if (std::exchange(ending_, false)) end();
}

/// What was unhooked while we were in it.
void Host::sweep() {
    hooks_.remove_if([](const Hook& h) { return h.dead; });
    rearm();
}

bool Host::listening() const {
    return std::ranges::any_of(hooks_, [](const Hook& h) { return h.kind == Kind::server && !h.dead; });
}

std::string Host::said_again(std::string_view line) const {
    const auto split = [](std::string_view l) {
        std::string_view tags;
        if (l.starts_with('@')) {
            const auto end = std::min(l.find(' '), l.size());
            tags = l.substr(1, end - 1);
            l.remove_prefix(end);
        }
        while (l.starts_with(' ')) l.remove_prefix(1);
        return std::pair{tags, l};
    };
    const auto [tags, words] = split(line);
    const auto [had, heard] = split(heard_);
    auto a = words, b = heard;
    if (had.empty() || client::next_word(a) != client::next_word(b) || client::next_word(a) != client::next_word(b)) return std::string{line};

    std::string all{tags};
    for (auto rest = had; !rest.empty();) {
        const auto tag = client::next_item(rest, ';');
        if (tag.empty() || irc::Tags{tags}.has(tag.substr(0, tag.find('=')))) continue;
        all.append(all.empty() ? "" : ";").append(tag);
    }
    return "@" + all + " " + std::string{words};
}

bool Host::line(app::Core::Model& m, NetId net, const std::string& raw) {
    model(m);
    const auto before = std::exchange(heard_, raw);
    struct Back { std::string& now; const std::string& before; ~Back() { now = before; } } back{heard_, before};
    std::string_view line = raw;
    hexchat_event_attrs attrs{};
    if (line.starts_with('@')) {
        const auto end = std::min(line.find(' '), line.size());
        if (const auto time = irc::Tags{line.substr(1, end - 1)}.get("time"))
            if (const auto t = client::parse_time(*time)) attrs.server_time_utc = std::chrono::system_clock::to_time_t(*t);
        line.remove_prefix(end);
        while (line.starts_with(' ')) line.remove_prefix(1);
    }
    const auto at = front();
    const Tab tab = at.net == net ? at : Tab{net, BufferId::server};
    const auto call = [&](const Hook& h) {
        Words w{line, false};   // each its own: they may write in it
        if (!h.attrs) return reinterpret_cast<hexchat_word_cb*>(h.call)(w.word, w.eol, h.data);
        auto a = attrs;
        return reinterpret_cast<hexchat_word_attrs_cb*>(h.call)(w.word, w.eol, &a, h.data);
    };
    auto rest = line;
    auto name = client::next_word(rest);
    if (name.starts_with(':')) name = client::next_word(rest);
    return ask(Kind::server, "RAW LINE", tab, call) || ask(Kind::server, name, tab, call);
}

bool Host::typed(app::Core::Model& m, Tab tab, const std::string& text) {
    model(m);
    const bool command = text.starts_with('/');
    const auto line = std::string_view{text}.substr(command);
    auto rest = line;
    return ask(Kind::command, command ? client::next_word(rest) : "", tab, [&](const Hook& h) {
        Words w{line, true};
        return reinterpret_cast<hexchat_word_cb*>(h.call)(w.word, w.eol, h.data);
    });
}

bool Host::printing(Tab tab, std::string_view event, const std::vector<std::string>& args, client::Time at) {
    if (hooks_.empty()) return false;
    return ask(Kind::print, event, tab, [&](const Hook& h) {
        Words w{event, args};
        if (!h.attrs) return reinterpret_cast<hexchat_print_cb*>(h.call)(w.word, h.data);
        hexchat_event_attrs a{std::chrono::system_clock::to_time_t(at)};
        return reinterpret_cast<hexchat_print_attrs_cb*>(h.call)(w.word, &a, h.data);
    });
}

// ── timers and descriptors ──────────────────────────────────────────────

std::shared_ptr<app::Alarm> Host::alarm() const {
    const bool any = std::ranges::any_of(hooks_, [](const Hook& h) { return (h.kind == Kind::timer || h.kind == Kind::fd) && !h.dead; });
    return any ? alarm_ : nullptr;
}

namespace {

#ifdef _WIN32
short events_of(int) { return 0; }
#else
short events_of(int flags) {
    return static_cast<short>((flags & HEXCHAT_FD_READ ? POLLIN : 0) | (flags & HEXCHAT_FD_WRITE ? POLLOUT : 0) | (flags & HEXCHAT_FD_EXCEPTION ? POLLPRI : 0));
}
#endif

/// What `h` waits for has come, of HEXCHAT_FD_*; -1 if it never will.
int ready(const Hook& h) {
#ifdef _WIN32
    if (h.flags & HEXCHAT_FD_NOTSOCKET) return h.flags & 7;
    const auto s = static_cast<SOCKET>(h.fd);
    fd_set in, out, bad;
    FD_ZERO(&in), FD_ZERO(&out), FD_ZERO(&bad);
    if (h.flags & HEXCHAT_FD_READ) FD_SET(s, &in);
    if (h.flags & HEXCHAT_FD_WRITE) FD_SET(s, &out);
    if (h.flags & HEXCHAT_FD_EXCEPTION) FD_SET(s, &bad);
    timeval now{};
    if (::select(0, &in, &out, &bad, &now) < 0) return -1;
    return (FD_ISSET(s, &in) ? HEXCHAT_FD_READ : 0) | (FD_ISSET(s, &out) ? HEXCHAT_FD_WRITE : 0) | (FD_ISSET(s, &bad) ? HEXCHAT_FD_EXCEPTION : 0);
#else
    pollfd p{h.fd, events_of(h.flags), 0};
    if (::poll(&p, 1, 0) <= 0) return 0;
    if (p.revents & POLLNVAL) return -1;
    if (p.revents & (POLLHUP | POLLERR)) return h.flags & 7;   // to read that it's over
    return (p.revents & POLLIN ? HEXCHAT_FD_READ : 0) | (p.revents & POLLOUT ? HEXCHAT_FD_WRITE : 0) | (p.revents & POLLPRI ? HEXCHAT_FD_EXCEPTION : 0);
#endif
}

}  // namespace

void Host::due(app::Core::Model& m) {
    model(m);
    const auto now = Clock::now();
    ++depth_;
    for (auto& h : hooks_) {
        if (h.dead) continue;
        if (h.kind == Kind::timer && h.when <= now) {
            h.when = now + h.every;
            h.plugin->context = front();
            if (!reinterpret_cast<hexchat_timer_cb*>(h.call)(h.data)) h.dead = true;
        } else if (h.kind == Kind::fd) {
            const int what = ready(h);
            if (what < 0) h.dead = true;
            if (what <= 0) continue;
            h.plugin->context = front();
            if (!reinterpret_cast<hexchat_fd_cb*>(h.call)(h.fd, what, h.data)) h.dead = true;
        }
    }
    if (--depth_ == 0) settle();
}

void Host::rearm() {
    std::optional<Clock::time_point> when;
    std::vector<app::Alarm::Fd> fds;
    for (const auto& h : hooks_) {
        if (h.dead) continue;
        if (h.kind == Kind::timer) when = when ? std::min(*when, h.when) : h.when;
        if (h.kind == Kind::fd) fds.push_back({h.fd, events_of(h.flags)});
    }
    if (!when && fds.empty()) return;
    if (!alarm_) alarm_ = std::make_shared<app::Alarm>();
    alarm_->set(when, std::move(fds));
}

// ── hooks ───────────────────────────────────────────────────────────────

Hook* Host::add(Hook hook) {
    // of the same importance, the newest comes first
    const auto before = std::ranges::find_if(hooks_, [&](const Hook& h) { return h.pri <= hook.pri; });
    auto* added = &*hooks_.insert(before, std::move(hook));
    if (depth_ == 0) rearm();
    return added;
}

void* Host::remove(Hook* hook) {
    const auto it = std::ranges::find_if(hooks_, [&](const Hook& h) { return &h == hook; });
    if (it == hooks_.end() || it->dead) return nullptr;
    it->dead = true;
    void* data = it->data;
    if (depth_ == 0) sweep();
    return data;
}

const Hook* Host::command(std::string_view name) const {
    const auto it = std::ranges::find_if(hooks_, [&](const Hook& h) { return h.kind == Kind::command && !h.dead && same(h.name, name); });
    return it == hooks_.end() ? nullptr : &*it;
}

std::vector<std::string> Host::commands() const {
    std::vector<std::string> out;
    for (const auto& h : hooks_)
        if (h.kind == Kind::command && !h.dead && !h.name.empty()) out.push_back(irc::fold(h.name, irc::CaseMapping::ascii));
    std::ranges::sort(out);
    const auto twice = std::ranges::unique(out);
    out.erase(twice.begin(), twice.end());
    return out;
}

// ── loading ─────────────────────────────────────────────────────────────

#ifdef __APPLE__
std::filesystem::path bundle_resources() {
    std::string exe(4096, '\0');
    auto size = static_cast<std::uint32_t>(exe.size());
    if (::_NSGetExecutablePath(exe.data(), &size) != 0) return {};
    std::error_code ec;
    const auto real = std::filesystem::canonical(exe.c_str(), ec);      // it may have been started by a link to it
    if (ec) return {};
    auto dir = real.parent_path().parent_path() / "Resources";
    return std::filesystem::is_directory(dir / "lib/nexchat/plugins", ec) ? dir : std::filesystem::path{};
}
#endif

std::string library_dir() {
    for (const char* name : {"NEXCHAT_LIBDIR", "HEXCHAT_LIBDIR"})
        if (const char* dir = std::getenv(name); dir && *dir) return dir;
#ifdef _WIN32
    wchar_t exe[32768];
    ::GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    const auto dir = (std::filesystem::path{exe}.parent_path().parent_path() / "lib" / "nexchat" / "plugins").u8string();   // nexchat.exe is in bin
    return {dir.begin(), dir.end()};
#else
#ifdef __APPLE__
    if (const auto in = bundle_resources(); !in.empty()) return (in / "lib/nexchat/plugins").string();
#elif defined NX_PORTABLE
    std::error_code none;
    if (const auto dir = std::filesystem::canonical("/proc/self/exe", none).parent_path().parent_path() / "lib/nexchat/plugins";   // nexchat is in bin
        std::filesystem::is_directory(dir, none)) return dir.string();
#endif
    return NX_PLUGIN_DIR;
#endif
}

void Host::model(app::Core::Model& m) {
    model_ = &m;
    if (waiting_ && !shell().tabs.empty()) start(m);
}

void Host::start(app::Core::Model& m) {
    model_ = &m;
    waiting_ = shell().tabs.empty();
    if (waiting_) return;
    // the Flatpak's add-ons are mounted in the first one
    for (const auto& dir : {std::string{"/app/extensions/lib/nexchat/plugins"}, library_dir(), m.dir + "/addons"}) {
        std::vector<std::string> files;
        std::error_code ec;
        for (const auto& f : std::filesystem::directory_iterator{dir, ec})
            if (const auto path = f.path().string(); path.ends_with(suffix)) files.push_back(path);
        std::ranges::sort(files);
        for (const auto& path : files)
            if (const auto did = load(path, ""); !did) app::star(front(), did.error());
    }
}

void Host::end() {
    if (!model_) return;
    if (depth_ > 0) return void(ending_ = true);   // one of them is running, and it's to come back to its code
    while (!plugins_.empty()) (void)close(std::prev(plugins_.end()), false);
}

std::list<std::unique_ptr<Plugin>>::iterator Host::find(std::string_view name) {
    const auto file = file_of(name);
    return std::ranges::find_if(plugins_, [&](const auto& p) {
        const auto its = file_of(p->path);
        return same(p->name, name) || same(its, file) || same(its, file + std::string{suffix});
    });
}

std::expected<void, std::string> Host::load(const std::string& path, std::string arg) {
    if (std::ranges::any_of(plugins_, [&](const auto& p) { return p->path == path; })) return std::unexpected(file_of(path) + " is loaded already");
    std::string why;
    auto p = std::make_unique<Plugin>();
    static_cast<hexchat_plugin&>(*p) = {};
    fill(*p);
    p->library = open_library(path, why);
    if (!p->library) return std::unexpected("Can't load it: " + why);
    using Init = int(hexchat_plugin*, char**, char**, char**, char*);
    auto* init = function<Init>(p->library, "hexchat_plugin_init");
    if (!init) {
        close_library(p->library);
        return std::unexpected(file_of(path) + " isn't a plugin");
    }
    p->path = path;
    p->name = file_of(path);
    p->context = front();
    const auto it = plugins_.insert(plugins_.end(), std::move(p));
    auto& plugin = **it;
    char *name = nullptr, *desc = nullptr, *version = nullptr;
    // it reads its settings by its name, before it has told us
    using Info = void(char**, char**, char**, void**);
    if (auto* info = function<Info>(plugin.library, "hexchat_plugin_get_info")) {
        void* reserved = nullptr;
        info(&name, &desc, &version, &reserved);
        if (name && *name) plugin.name = name;
    }
    ++depth_;
    const int ok = init(&plugin, &name, &desc, &version, arg.empty() ? nullptr : arg.data());
    --depth_;
    if (name && *name) plugin.name = name;
    plugin.desc = desc ? desc : "";
    plugin.version = version ? version : "";
    if (depth_ == 0) sweep();   // else one of a hook's: they're being gone through
    if (!ok) {
        (void)close(it, false);
        return std::unexpected(file_of(path) + " couldn't start");
    }
    nx_ui_plugins_changed();
    return {};
}

std::expected<void, std::string> Host::close(std::list<std::unique_ptr<Plugin>>::iterator it, bool ask_it) {
    auto& p = **it;
    using Deinit = int(hexchat_plugin*);
    ++depth_;
    p.context = front();
    auto* deinit = function<Deinit>(p.library, "hexchat_plugin_deinit");
    const bool agreed = !deinit || deinit(&p);
    --depth_;
    if (ask_it && !agreed) return std::unexpected(p.name + " doesn't want to be unloaded");
    for (auto& h : hooks_)
        if (h.plugin == &p) h.dead = true;
    if (depth_ == 0) sweep();
    close_library(p.library);
    plugins_.erase(it);
    nx_ui_plugins_changed();
    return {};
}

std::expected<void, std::string> Host::unload(std::string_view name) {
    const auto it = find(name);
    if (it == plugins_.end()) return std::unexpected("There's no plugin " + std::string{name});
    if (depth_ > 0) return std::unexpected("A plugin can't unload one: use a /timer");   // its code is still running
    return close(it, true);
}

std::expected<void, std::string> Host::reload(std::string_view name) {
    const auto it = find(name);
    if (it == plugins_.end()) return std::unexpected("There's no plugin " + std::string{name});
    const auto path = (*it)->path;
    if (const auto did = unload(name); !did) return did;
    return load(path, "");
}

}  // namespace nx::plugin
