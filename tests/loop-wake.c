/* The core's loop inside jaal's (src/fe-core/runtime/loop.c): work that
 * another thread hands to GLib while the helper waits must end the wait.
 * It once didn't, and a finished download showed only at the next key. */

#include <stdio.h>
#include <glib.h>

#include "loop.h"

static gint ran;

static gboolean
work (gpointer data)
{
	g_atomic_int_set (&ran, 1);
	return G_SOURCE_REMOVE;
}

static gpointer
other_thread (gpointer data)
{
	g_usleep (100 * 1000);		/* the helper is in its wait by now */
	g_idle_add (work, NULL);
	return NULL;
}

static gpointer
helper (gpointer data)
{
	nx_loop_wait ();
	return NULL;
}

int
main (void)
{
	GThread *t, *h;
	gint64 start;

	/* what bounds the wait if nothing ends it */
	g_timeout_add_seconds (5, work, NULL);
	nx_loop_run ();
	start = g_get_monotonic_time ();
	h = g_thread_new ("helper", helper, NULL);
	t = g_thread_new ("other", other_thread, NULL);
	g_thread_join (h);
	g_thread_join (t);
	nx_loop_run ();
	if (!g_atomic_int_get (&ran) || g_get_monotonic_time () - start > 2 * G_USEC_PER_SEC)
	{
		printf ("FAIL: another thread's work waited for something else\n");
		return 1;
	}
	printf ("ok: another thread's work ends the wait\n");
	return 0;
}
