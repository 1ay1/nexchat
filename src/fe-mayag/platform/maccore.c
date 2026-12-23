/* maccore.c: what nexchat does about what mac.m hears */

#include "config.h"

#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"
#include "../../common/fe.h"
#include "../../common/outbound.h"
#include "../../common/server.h"
#include "../../common/text.h"
#include "../../common/util.h"

#include "loop.h"
#include "mac.h"

/* AppKit calls us on the main thread, which owns GLib's context: GLib then
   doesn't end the wait for new work, so do it here. Without that a link or a
   wake from sleep waits for the next key or server line. */
static void
later (GSourceFunc func, gpointer data, GDestroyNotify done)
{
	g_idle_add_full (G_PRIORITY_DEFAULT_IDLE, func, data, done);
	nx_loop_wake ();
}

static gboolean
open_url (gpointer url)
{
	if (current_sess)
	{
		char *cmd = g_strdup_printf ("URL %s", (char *) url);
		handle_command (current_sess, cmd, FALSE);
		g_free (cmd);
	}
	return G_SOURCE_REMOVE;
}

void
nx_mac_open_url (const char *url)
{
	later (open_url, g_strdup (url), g_free);
}

static gboolean
quit (gpointer unused)
{
	nx_core_quit ();
	return G_SOURCE_REMOVE;
}

void
nx_mac_quit (void)
{
	later (quit, NULL, NULL);
}

static gboolean
notification (gpointer p)
{
	char **a = p;
	nx_core_notification_picked (a[0], a[1]);
	return G_SOURCE_REMOVE;
}

void
nx_mac_notification (const char *tab, const char *reply)
{
	char **a = g_new0 (char *, 3);
	a[0] = g_strdup (tab ? tab : "");
	a[1] = g_strdup (reply);
	later (notification, a, (GDestroyNotify) g_strfreev);
}

typedef struct
{
	nx_files_done done;
	void *ud;
	char *path;
} chosen;

static gboolean
chosen_cb (gpointer p)
{
	chosen *c = p;

	c->done (c->ud, c->path);
	g_free (c->path);
	g_free (c);
	return G_SOURCE_REMOVE;
}

void
nx_mac_file_chosen (nx_files_done done, void *ud, const char *path)
{
	chosen *c = g_new0 (chosen, 1);

	c->done = done; c->ud = ud; c->path = g_strdup (path);
	later (chosen_cb, c, NULL);
}

/* A server that hasn't answered within a few seconds is reconnected now,
   instead of after the full ping timeout (minutes). */
static gboolean
probe_timeout (gpointer d)
{
	GSList *l;

	for (l = serv_list; l; l = l->next)
	{
		server *s = l->data;
		if (s->connected && s->probe_sent && !s->probe_answered)
		{
			PrintText (s->server_session, _("* No answer after the network came back: reconnecting\n"));
			s->auto_reconnect (s, FALSE, -1);
		}
		s->probe_sent = FALSE;
	}
	*(guint *) d = 0;
	return G_SOURCE_REMOVE;
}

/* a connection made before is very likely dead even though no error came
   yet: ask each server */
static gboolean
network_back (gpointer data)
{
	static guint tag;
	gboolean any = FALSE;
	GSList *l;

	for (l = serv_list; l; l = l->next)
	{
		server *s = l->data;
		if (s->connected)
		{
			s->probe_sent = TRUE;
			s->probe_answered = FALSE;
			/* the lag meter's own ping: answered quietly */
			tcp_sendf (s, "PING LAG%lu\r\n", make_ping_time ());
			s->lag_sent = make_ping_time ();
			lag_watch ();
			any = TRUE;
		}
		else if (!s->connecting && s->recondelay_tag)
		{
			/* waiting to reconnect: do it now, the network is here */
			fe_timeout_remove (s->recondelay_tag);
			s->recondelay_tag = 0;
			s->auto_reconnect (s, FALSE, -1);
		}
	}
	if (any)
	{
		if (tag)
			g_source_remove (tag);
		tag = g_timeout_add_seconds (8, probe_timeout, &tag);
	}
	return G_SOURCE_REMOVE;
}

void
nx_mac_network_back (void)
{
	later (network_back, NULL, NULL);
}

/* locked, or going to sleep: away on every network where you weren't
   already, and back on just those once you're back (an away you set
   yourself is left alone either way) */
static gboolean
locked_cb (gpointer p)
{
	const gboolean locked = GPOINTER_TO_INT (p);
	GSList *l;

	if (!prefs.hex_away_on_lock)
		return G_SOURCE_REMOVE;
	for (l = serv_list; l; l = l->next)
	{
		server *s = l->data;
		if (!s->connected || !s->server_session)
			continue;
		if (locked && !s->is_away)
		{
			handle_command (s->server_session, "AWAY", FALSE);
			s->away_by_lock = TRUE;
		}
		else if (!locked && s->away_by_lock)
		{
			/* is_away follows the server's 306/305: send BACK even if the
			   confirmation never came, it was our AWAY */
			s->away_by_lock = FALSE;
			s->p_set_back (s);
			g_free (s->last_away_reason);
			s->last_away_reason = NULL;
		}
	}
	return G_SOURCE_REMOVE;
}

void
nx_mac_locked (int locked)
{
	later (locked_cb, GINT_TO_POINTER (locked), NULL);
}
