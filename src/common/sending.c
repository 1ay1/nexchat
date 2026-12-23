/* What you said and the server doesn't have yet: see sending.h */

#include <string.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "fe.h"
#include "server.h"
#include "sending.h"
#include "text.h"
#include "util.h"

#define GIVE_UP 30		/* s without a word about it */

static int timer;

static session *
target_session (server *serv, const char *target)
{
	session *sess = find_channel (serv, (char *) target);
	return sess ? sess : find_dialog (serv, (char *) target);
}

static char *
plain (const char *s)
{
	char *p = strip_color (s, -1, STRIP_ALL);
	g_strchomp (p);
	return p;
}

/* a line nobody answered isn't "sending" for ever */
static int
give_up (void *unused)
{
	const gint64 now = g_get_monotonic_time ();
	gboolean more = FALSE;
	GSList *l;

	for (l = sess_list; l; l = l->next)
	{
		session *sess = l->data;
		if (!sess->sending || !sess->sending->len)
			continue;
		if (sending_queued (sess) || now - sess->sending_since < GIVE_UP * G_USEC_PER_SEC)
		{
			more = TRUE;
			continue;
		}
		PrintTextf (sess, _("*\tNo answer from the server about: %s\n"), sending_text (sess, 0));
		g_ptr_array_set_size (sess->sending, 0);
		fe_sending (sess);
	}
	if (!more)
		timer = 0;
	return more;
}

void
sending_add (server *serv, const char *target, const char *text)
{
	session *sess;

	if (!serv->have_echo || !serv->connected || !(sess = target_session (serv, target)))
		return;
	if (!sess->sending)
		sess->sending = g_ptr_array_new_with_free_func (g_free);
	g_ptr_array_add (sess->sending, g_strdup (text));
	sess->sending_since = g_get_monotonic_time ();
	if (!timer)
		timer = fe_timeout_add_seconds (5, give_up, NULL);
	fe_sending (sess);
}

/* Ours or another device's, on a bouncer; as it was, or without its colors,
   or cut at the length of a line */
void
sending_echoed (session *sess, const char *text)
{
	guint i;
	char *got;

	if (!sess || !sess->sending || !sess->sending->len)
		return;
	got = plain (text);
	for (i = 0; i < sess->sending->len; i++)
	{
		char *said = plain (g_ptr_array_index (sess->sending, i));
		gboolean same = !strcmp (said, got) || (strlen (got) > 100 && g_str_has_prefix (said, got));
		g_free (said);
		if (same)
		{
			/* they come back in order: those before it got lost */
			g_ptr_array_remove_range (sess->sending, 0, i + 1);
			sess->sending_since = g_get_monotonic_time ();
			fe_sending (sess);
			break;
		}
	}
	g_free (got);
}

void
sending_refused (server *serv, const char *target)
{
	session *sess = target_session (serv, target);

	/* why is what the server just said, and that's shown */
	if (sess && sess->sending && sess->sending->len)
	{
		g_ptr_array_remove_index (sess->sending, 0);
		fe_sending (sess);
	}
}

int
sending_count (session *sess)
{
	return sess->sending ? (int) sess->sending->len : 0;
}

const char *
sending_text (session *sess, int i)
{
	return i >= 0 && i < sending_count (sess) ? g_ptr_array_index (sess->sending, i) : NULL;
}

/* "PRIVMSG target :", which tags may come before */
static gboolean
is_for (const char *line, const char *target)
{
	gsize n = strlen (target);

	if (*line == '@' && (line = strchr (line, ' ')))
		line++;
	return line && !strncmp (line, "PRIVMSG ", 8) && !g_ascii_strncasecmp (line + 8, target, n) && line[8 + n] == ' ';
}

int
sending_queued (session *sess)
{
	server *serv = sess->server;
	GSList *l;
	int n = 0;

	if (!sess->channel[0])
		return 0;
	for (l = serv->outbound_queue; l; l = l->next)
		n += is_for ((char *) l->data + 1, sess->channel);		/* + 1: its priority */
	if (serv->unsent && serv->unsent->len)
	{
		char *all = g_strndup ((char *) serv->unsent->data, serv->unsent->len), *at = all, *end;
		for (; (end = strchr (at, '\n')); at = end + 1)
			n += is_for (at, sess->channel);
		g_free (all);
	}
	return n;
}

static int
drop_queued (session *sess)
{
	server *serv = sess->server;
	GSList *l, *next;
	int n = 0;

	for (l = serv->outbound_queue; l; l = next)
	{
		char *line = l->data;
		next = l->next;
		if (!is_for (line + 1, sess->channel))
			continue;
		serv->sendq_len -= strlen (line + 1);
		serv->outbound_queue = g_slist_delete_link (serv->outbound_queue, l);
		g_free (line);
		n++;
	}
	return n;
}

int
sending_stop (session *sess)
{
	int n = drop_queued (sess), waiting = sending_count (sess);

	if (!n)
		return 0;
	if (waiting)
		g_ptr_array_set_size (sess->sending, MAX (waiting - n, 0));
	PrintTextf (sess, ngettext ("*\tStopped: the last %d line wasn't sent\n", "*\tStopped: the last %d lines weren't sent\n", n), n);
	fe_sending (sess);
	return n;
}

void
sending_lost (server *serv)
{
	GSList *l;

	for (l = sess_list; l; l = l->next)
	{
		session *sess = l->data;
		int n, waiting;

		if (sess->server != serv)
			continue;
		waiting = sending_count (sess);
		n = MAX (sending_queued (sess), waiting);
		if (!n)
			continue;
		if (waiting == 1)
			PrintTextf (sess, _("*\tThe connection ended before this was sent: %s\n"), sending_text (sess, 0));
		else
			PrintTextf (sess, ngettext ("*\tThe connection ended before the last %d line was sent\n", "*\tThe connection ended before the last %d lines were sent\n", n), n);
		if (sess->sending)
			g_ptr_array_set_size (sess->sending, 0);
		fe_sending (sess);
	}
}

void
sending_free (session *sess)
{
	g_clear_pointer (&sess->sending, g_ptr_array_unref);
}
