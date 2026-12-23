/* GLib's main loop inside jaal's: see loop.h */

#include "config.h"

#include <glib.h>

#include "loop.h"

static GPollFD *fds;
static int n_fds, cap;
static int timeout;		/* ms, -1: none */

void
nx_loop_run (void)
{
	GMainContext *ctx = g_main_context_default ();
	static gboolean owned;
	int prio, i;
	const gint64 until = g_get_monotonic_time () + 10000;

	/* The main thread's for good, also while the helper waits: GLib signals
	   the wakeup descriptor for a source added by another thread (a finished
	   download, a looked-up host) only when some thread owns the context.
	   What the main thread itself adds doesn't signal: the program calls
	   nx_loop_wake after each message. */
	if (!owned && !(owned = g_main_context_acquire (ctx)))
		return;
	/* bounded, in time too: a flood of server lines still lets frames
	   through; what's left makes the next wait return at once */
	for (i = 0; i < 64 && g_main_context_iteration (ctx, FALSE) && g_get_monotonic_time () < until; i++)
		;
	g_main_context_prepare (ctx, &prio);
	while ((n_fds = g_main_context_query (ctx, prio, &timeout, fds, cap)) > cap)
	{
		cap = n_fds;
		fds = g_renew (GPollFD, fds, cap);
	}
}

void
nx_loop_wait (void)
{
	g_poll (fds, n_fds, timeout);
}

void
nx_loop_wake (void)
{
	g_main_context_wakeup (NULL);
}
