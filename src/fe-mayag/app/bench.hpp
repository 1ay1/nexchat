#pragma once
// SPDX-License-Identifier: MIT
// bench.hpp: what a frame costs in a window with a lot in it: 20,000 lines,
// 3,000 people, 80 tabs (tests/perf/window.py). NEXCHAT_SELFTEST=bench.

#include "app.hpp"

#include <algorithm>
#include <cstdio>
#include <functional>

namespace nx::gui {

template <class P>
int bench_program(mayag::AppConfig cfg) {
    cfg.size = {1280, 800};
    return run_headless<P>(std::move(cfg), [](auto& app) {
        State& s = state();
        app.send(msg::Line{});
        if (!app.settle([&](const auto&) { return s.win.sess.type == SessionView::channel && s.win.sess.users.size() > 10; }, std::chrono::seconds{10})) return 1;
        const nx_key home = s.cur, net = s.front()->net;
        nx_core_pref_set_int("text_max_lines", 20000);
        const char* names[] = {"alice", "bob", "carol", "dave", "erin", "frank", "heidi", "ivan"};
        const auto say = [&](Buffer& b, int i) {
            std::string t = std::string{names[i / 3 % 8]} + "\tmessage " + std::to_string(i) + " about the build, see https://example.org/" + std::to_string(i);
            if (i % 3 == 0) t += " and \00304some colour\017, \002bold\002, then enough words after it that the line has to wrap at least once in a window of this size, bob";
            s.print(b, std::move(t), 1'800'000'000 + i * 7, NX_LINE_MSG);
        };
        for (int i = 0; i < 20000; ++i) say(*s.front(), i);
        auto& people = s.front()->users;
        for (int i = 0; i < 3000; ++i) people.push_back({.nick = "person" + std::to_string(i)});
        s.front()->users_rev = ++s.users_rev;
        for (nx_key i = 0; i < 80; ++i) {
            const auto name = "#channel-" + std::to_string(i);
            nx_ui_buffer_new(900000 + i, net, NX_BUF_CHANNEL, name.c_str(), 0);
            for (int k = 0; k < 300; ++k) say(*s.buf(900000 + i), k);
        }
        s.stale = true;
        for (int i = 0; i < 5; ++i) app.send(msg::Line{});

        std::printf("%-24s %8s %8s %8s   %s\n", "ms", "median", "p99", "worst", "median: update, view, cascade, layout, paint | software raster");
        const auto measure = [&](const char* what, int n, const std::function<void(int)>& act) {
            std::vector<double> all;
            std::vector<FrameTiming> each;
            for (int i = 0; i < n + 5; ++i) {
                act(i);
                if (i < 5) continue;        // warm
                const FrameTiming& t = app.latency().last();
                all.push_back(t.update_ms + t.view_ms + t.cascade_ms + t.layout_ms + t.paint_ms);
                each.push_back(t);
            }
            std::ranges::sort(all);
            const auto mid = [&](double FrameTiming::* part) {
                std::ranges::sort(each, {}, part);
                return each[each.size() / 2].*part;
            };
            std::printf("%-24s %8.2f %8.2f %8.2f   %.2f %.2f %.2f %.2f %.2f | %.2f\n", what, all[all.size() / 2], all[all.size() * 99 / 100], all.back(),
                        mid(&FrameTiming::update_ms), mid(&FrameTiming::view_ms), mid(&FrameTiming::cascade_ms), mid(&FrameTiming::layout_ms),
                        mid(&FrameTiming::paint_ms), mid(&FrameTiming::render_ms));
            std::fflush(stdout);
        };
        const auto turn = [&](std::uint64_t node, float by) { app.window().scroll(app.center_of(node), {0, by}); app.tick(); };
        const auto point = [&](std::uint64_t node, int i) { app.window().move_to(app.center_of(node) + Vec2{static_cast<float>(i % 7), static_cast<float>(i * 13 % 300) - 150}); app.tick(); };
        measure("a letter typed", 200, [&](int i) { if (i % 60 == 59) app.press_key(Key::enter); else app.type("a"); });
        measure("a line arrives", 200, [&](int i) { say(*s.front(), 30000 + i); app.send(msg::Line{}); });
        measure("...in another tab", 200, [&](int i) { say(*s.buf(900003), 30000 + i); app.send(msg::Line{}); });
        measure("scrolling the chat", 200, [&](int) { turn(node_id("chat"), 40); });
        measure("pointer over the chat", 200, [&](int i) { point(node_id("chat"), i); });
        measure("scrolling the people", 200, [&](int) { turn(node_id("ulist-area"), -30); });
        measure("pointer over the people", 200, [&](int i) { point(node_id("ulist-area"), i); });
        measure("pointer over the tabs", 200, [&](int i) { point(node_id("tree-row-area"), i); });
        measure("another tab", 60, [&](int i) { s.show(i % 2 ? home : 900003, false); s.stale = true; app.send(msg::Line{}); });
        s.show(home, false);
        app.send(msg::Line{});
        measure("the window's edge pulled", 60, [&](int i) { app.window().resize({1280.0f - static_cast<float>(i % 40) * 4, 800}); app.tick(); });
        return 0;
    });
}

}  // namespace nx::gui
