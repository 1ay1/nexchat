#pragma once
// program.hpp: the part of a jaal program that every UI shares
//
// Both UIs are jaal programs: fe-maya draws in the terminal, fe-mayag in a
// window. The core reaches them as one more source of messages: the stream
// below sends CoreReady when GLib has work, and the program's update answers
// with run_core(), on its own thread, where the core lives.
//
//     using Msg = std::variant<nx::CoreReady, ...>;
//     static Sub subscribe(const Model&) { return nx::core_stream<Sub, Msg>(); }
//     static Cmd update(Model&, nx::CoreReady) { nx::run_core(); ... }

#include "loop.h"

#include <jaal/jaal.hpp>

#include <semaphore>
#include <stop_token>
#include <string>

namespace nx {

/// GLib has something ready.
struct CoreReady {};

namespace detail {
/// The main thread has dispatched: the helper may wait again.
inline std::counting_semaphore<8> core_ran{0};

/// The helper thread: say so when GLib's descriptors are ready, then hold
/// off until the main thread has dispatched them.
template <class Msg>
void core_wait(jaal::Sink<Msg> out, std::stop_token stop) {
    const std::stop_callback end{stop, [] { core_ran.release(); nx_loop_wake(); }};
    while (!stop.stop_requested()) {
        if (!out.send(CoreReady{})) return;
        core_ran.acquire();
        if (stop.stop_requested()) return;
        nx_loop_wait();
    }
}
}  // namespace detail

template <class Sub, class Msg>
[[nodiscard]] Sub core_stream() { return Sub::stream(std::string{"core"}, &detail::core_wait<Msg>); }

/// The answer to CoreReady.
inline void run_core() {
    nx_loop_run();
    detail::core_ran.release();
}

}  // namespace nx
