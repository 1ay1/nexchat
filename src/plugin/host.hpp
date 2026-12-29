// SPDX-License-Identifier: MIT
#pragma once
// nx::plugin::Host — the plugins and what they've hooked into. What they call
// (hexchat-plugin.h) is in api.cpp; the UI's window on them in window.cpp.
//
// A plugin runs on the program's thread, in the middle of an update of Core's
// (app/hooks.hpp): what it does is done when the call returns.
//
//   host().start(core);          // once the settings are read
//   host().end();                // when Core is Gone

#include <expected>
#include <filesystem>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../app/hooks.hpp"
#include "../app/shell/shell.hpp"

#define NEXCHAT_PLUGIN_HOST
#include "hexchat-plugin.h"

namespace nx::plugin {

struct Plugin;

/// word[] and word_eol[]: 32 of each, those past the last are "".
class Words {
public:
    /// `quotes`: "several words" are one.
    Words(std::string_view line, bool quotes);
    /// A text event's name, and what's in it.
    Words(std::string_view name, const std::vector<std::string>& args);
    Words(const Words&) = delete;
    Words& operator=(const Words&) = delete;

    static constexpr int most = 32;
    char* word[most + 1];
    char* eol[most + 1];

private:
    char        none_[1] = {0};
    std::string words_, line_;
};

using Clock = app::Alarm::Clock;

}  // namespace nx::plugin

struct _hexchat_hook {
    enum class Kind : unsigned char { command, server, print, timer, fd };
    Kind                         kind;
    nx::plugin::Plugin*          plugin;
    std::string                  name;
    int                          pri = 0;
    void                       (*call)() = nullptr;
    void*                        data = nullptr;
    bool                         attrs = false;       ///< call takes hexchat_event_attrs too
    std::string                  help;
    std::chrono::milliseconds    every{};
    nx::plugin::Clock::time_point when{};
    int                          fd = -1, flags = 0;
    bool                         dead = false;        ///< unhooked: goes when nobody is in it
};

struct _hexchat_list {
    using Value = std::variant<std::monostate, std::string, long long, void*>;
    const char* const*              fields = nullptr;
    std::vector<std::vector<Value>> rows;             ///< a value for each field
    std::size_t                     at = 0;           ///< 1 is the first: next() comes before it
};

namespace nx::plugin {

using Hook = _hexchat_hook;
using List = _hexchat_list;

struct Plugin : hexchat_plugin {
    std::string                        name, version, desc, path;
    void*                              library = nullptr;
    client::Tab                        context;
    std::map<std::string, std::string> answers;       ///< what it was told last: it has pointers to them
    std::list<List>                    lists;
};

class Host final : public app::Hooks {
public:
    /// Load what's installed and what's in addons/, once there's a tab to say things in.
    void start(app::Core::Model& m);
    void end();
    void model(app::Core::Model& m);
    [[nodiscard]] app::Core::Model& core() { return *model_; }
    [[nodiscard]] bool running() const { return model_ != nullptr; }

    // app::Hooks
    [[nodiscard]] bool listening() const override;
    bool line(app::Core::Model& m, client::NetId net, const std::string& raw) override;
    [[nodiscard]] std::string said_again(std::string_view line) const override;
    bool typed(app::Core::Model& m, client::Tab tab, const std::string& text) override;
    void due(app::Core::Model& m) override;
    [[nodiscard]] std::shared_ptr<app::Alarm> alarm() const override;

    /// A text event, before it's shown. True: it was eaten.
    bool printing(client::Tab tab, std::string_view event, const std::vector<std::string>& args, client::Time at);

    /// "" for no argument. The error is for the person.
    std::expected<void, std::string> load(const std::string& path, std::string arg);
    /// By its name, or its file's.
    std::expected<void, std::string> unload(std::string_view name);
    std::expected<void, std::string> reload(std::string_view name);

    Hook* add(Hook hook);
    void* remove(Hook* hook);
    /// The command `name` of a plugin's, if there is one.
    [[nodiscard]] const Hook* command(std::string_view name) const;
    [[nodiscard]] std::vector<std::string> commands() const;

    [[nodiscard]] const std::list<std::unique_ptr<Plugin>>& plugins() const { return plugins_; }
    /// As their engines tell of them. Plugins too: they have settings of their own.
    [[nodiscard]] std::list<Plugin>& scripts() { return scripts_; }

private:
    std::string heard_;   ///< the server's line the hooks are being asked about
    bool ending_ = false; ///< end() was called from inside a hook
    template <class Call> bool ask(Hook::Kind kind, std::string_view name, client::Tab tab, Call call);
    std::list<std::unique_ptr<Plugin>>::iterator find(std::string_view name);
    std::expected<void, std::string> close(std::list<std::unique_ptr<Plugin>>::iterator it, bool ask_it);
    void sweep();
    void settle();
    void rearm();

    app::Core::Model*                  model_ = nullptr;
    bool                               waiting_ = false;    ///< start() was before there was a tab
    std::list<Hook>                    hooks_;        ///< who's asked first comes first
    std::list<std::unique_ptr<Plugin>> plugins_;
    std::list<Plugin>                  scripts_;
    std::shared_ptr<app::Alarm>        alarm_;
    int                                depth_ = 0;    ///< of callbacks we're in
};

Host& host();

/// Where the plugins that come with nexchat are.
[[nodiscard]] std::string library_dir();
#ifdef __APPLE__
/// nexchat.app/Contents/Resources; empty when it isn't run from there.
[[nodiscard]] std::filesystem::path bundle_resources();
#endif

/// The functions of hexchat-plugin.h, in the order a plugin expects them.
void fill(hexchat_plugin& ph);

[[nodiscard]] inline hexchat_context* context_of(client::Tab tab) { return reinterpret_cast<hexchat_context*>(app::key_of(tab)); }
[[nodiscard]] inline client::Tab tab_of(const hexchat_context* c) { return app::tab_of(reinterpret_cast<nx_key>(c)); }

/// In api.cpp: "channels", "users"… as `tab` has them, or nothing.
[[nodiscard]] std::optional<List> list_of(std::string_view name, client::Tab tab);

}  // namespace nx::plugin
