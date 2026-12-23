/* GLib's main loop inside jaal's.
 *
 * The core is GLib's: its sockets, timers and idles sit in the default main
 * context, and it runs on one thread. jaal, the runtime of both UIs, owns
 * that thread. So the main thread dispatches GLib whenever something is
 * ready (nx_loop_run), and a helper thread does only the waiting
 * (nx_loop_wait), on a copy of the file descriptors GLib gave us. GLib's own
 * wakeup descriptor is among them: a source added on any other thread ends
 * the wait, and so does nx_loop_wake. program.hpp makes a jaal stream of it.
 */
#ifndef NEXCHAT_LOOP_H
#define NEXCHAT_LOOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Main thread, not while nx_loop_wait runs: dispatch what's ready, then note
   what to wait for. */
void nx_loop_run (void);
/* The helper thread: return when something is ready, or a timer is due. */
void nx_loop_wait (void);
/* Any thread: end the wait. */
void nx_loop_wake (void);

/* The core has shut down (fe_exit): the program should stop. */
int nx_core_done (void);

#ifdef __cplusplus
}
#endif

#endif
