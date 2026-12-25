/* The send queue (net_throttle).

   An IRC server takes a few lines at once from a client and then one every
   second or two; what comes faster waits in its buffer, and a client that
   overfills that is dropped ("Excess Flood"). So lines are held back here,
   by the server's own arithmetic: ircu's, which every server since is at
   least as generous as. A line costs 2 seconds (and one more for every 120
   bytes after its command), and a connection may run 10 seconds ahead: five
   lines at once, then one every two seconds. A server that speaks
   message-tags is a current one (Ergo, InspIRCd 3, UnrealIRCd 5 and later),
   and those take a line a second: there a line costs 1.

   That was HexChat's queue too. What's different:

   What you type doesn't wait for what the program asks. A channel joined is
   four questions (its modes, who's in it, what was missed, what was read),
   a login a dozen. In one queue, in turn, a line typed after joining six
   channels went out a minute later. Here lines have classes, the best goes
   first, and the lower ones leave room: the program's own questions stop
   two lines short of the limit, so that two typed lines always go at once.

      5  PING and PONG                 (never held back: the connection lives by them)
      4  a command you typed
      3  what you say                  (after commands: a long paste doesn't hold up /part)
      2  what the program does         (auto-join, the nick, away)
      1  what the program asks, that you'd see
                                       (CHATHISTORY, MARKREAD, METADATA, MONITOR, typing notices)
      0  what it asks for its own books
                                       (WHO, MODE #chan, USERHOST)

   So after joining twenty channels, what was missed in each comes before
   who is in any of them. Among its own questions, the ones about the tab in
   front go first.

   Nothing is held back while logging in (a server doesn't count that), nor
   through a bouncer (soju and ZNC do this themselves towards the network,
   and have no limit towards us).

   A question that a newer one makes pointless is replaced, not sent: an
   older "read up to" for the same tab, an older typing notice. A typing
   notice still queued when the message itself goes is dropped.

   A command the server doesn't know. A capability can promise more than the
   connection keeps: a bouncer offers one and passes the command on to a
   network that never heard of it, which answers "Unknown command" every
   time. What the program sent by itself and got that answer for is not sent
   again on this connection, and the answer isn't shown: nobody asked.

   The clock is the monotonic one, in milliseconds, and the timer is set for
   the moment the next line may go (HexChat looked every half second, by a
   clock in whole seconds). */

#include <string.h>
#include <glib.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "fe.h"
#include "server.h"
#include "bouncer.h"
#include "sendq.h"

#define WINDOW 10000		/* ms a connection may be ahead of the server */

enum { Q_BOOKS, Q_ASKS, Q_DOES, Q_SAID, Q_TYPED, Q_ALIVE };

static gboolean typing;

gboolean
sendq_typing (gboolean now)
{
	gboolean was = typing;

	typing = now;
	return was;
}

/* ---- commands the server doesn't know ---- */

typedef struct
{
	gboolean automatic;	/* the program sent it by itself on this connection */
	gboolean dead;			/* ...and was told the server doesn't know it */
	gint64 typed_at;		/* when it was last typed (ms; 0: never) */
} verb_state;

static GHashTable *verbs;	/* server -> (VERB -> verb_state) */

static verb_state *
verb_get (server *serv, const char *verb, int len, gboolean make)
{
	GHashTable *of;
	verb_state *st;
	char *key;

	if (len <= 0)
		return NULL;
	if (!verbs)
	{
		if (!make)
			return NULL;
		verbs = g_hash_table_new_full (NULL, NULL, NULL, (GDestroyNotify) g_hash_table_destroy);
	}
	of = g_hash_table_lookup (verbs, serv);
	if (!of)
	{
		if (!make)
			return NULL;
		of = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
		g_hash_table_insert (verbs, serv, of);
	}
	key = g_ascii_strup (verb, len);
	st = g_hash_table_lookup (of, key);
	if (!st && make)
	{
		st = g_new0 (verb_state, 1);
		g_hash_table_insert (of, key, st);
		return st;
	}
	g_free (key);
	return st;
}

void
sendq_reset (server *serv)
{
	serv->sendq_next = 0;
	if (verbs)
		g_hash_table_remove (verbs, serv);
}

/* the line's command (after any tags) and how long it is */
static const char *
verb_of (const char *line, int *len)
{
	const char *v = line, *e;

	if (*v == '@')
	{
		v = strchr (v, ' ');
		if (!v)
		{
			*len = 0;
			return line;
		}
		while (*v == ' ')
			v++;
	}
	for (e = v; *e && *e != ' ' && *e != '\r' && *e != '\n'; e++)
		;
	*len = (int) (e - v);
	return v;
}

static gboolean
verb_is (const char *v, int len, const char *name)
{
	return (int) strlen (name) == len && !g_ascii_strncasecmp (v, name, len);
}

gboolean
sendq_wanted (server *serv, const char *line)
{
	int len;
	const char *v = verb_of (line, &len);
	verb_state *st = verb_get (serv, v, len, TRUE);

	if (!st)
		return TRUE;
	if (typing)
	{
		st->typed_at = g_get_monotonic_time () / 1000;
		return TRUE;
	}
	if (st->dead)
		return FALSE;
	st->automatic = TRUE;
	return TRUE;
}

gboolean
sendq_refused (server *serv, const char *verb)
{
	/* what a connection can't do without: an "unknown" to one of these is
	   news, and it's tried again */
	static const char * const core[] = {
		"PING", "PONG", "NICK", "USER", "PASS", "CAP", "AUTHENTICATE", "JOIN", "PART", "PRIVMSG",
		"NOTICE", "QUIT", "MODE", "AWAY", "TOPIC", "KICK", "INVITE", "WHOIS", "NAMES", "LIST",
	};
	int len = verb ? (int) strlen (verb) : 0;
	verb_state *st = verb ? verb_get (serv, verb, len, FALSE) : NULL;
	gsize i;

	if (!st || !st->automatic)
		return FALSE;
	for (i = 0; i < G_N_ELEMENTS (core); i++)
		if (verb_is (verb, len, core[i]))
			return FALSE;
	st->dead = TRUE;
	/* typed a moment ago: the answer may be to that, and is theirs to see */
	return !st->typed_at || g_get_monotonic_time () / 1000 - st->typed_at > 15000;
}

/* its first parameter (the channel or nick it's about) and how long that is */
static const char *
target_of (const char *line, int *len)
{
	int vl;
	const char *t = verb_of (line, &vl) + vl, *e;

	while (*t == ' ')
		t++;
	for (e = t; *e && *e != ' ' && *e != '\r' && *e != '\n'; e++)
		;
	*len = (int) (e - t);
	return t;
}

static gboolean
same_target (const char *a, const char *b)
{
	int al, bl;
	const char *at = target_of (a, &al), *bt = target_of (b, &bl);

	return al == bl && al > 0 && !g_ascii_strncasecmp (at, bt, al);
}

/* "MODE #chan" and "MODE #chan b" ask; "MODE #chan +o x" changes */
static gboolean
mode_asks (const char *v)
{
	const char *m = strchr (v, ' '), *end;

	if (!m)
		return TRUE;
	while (*m == ' ')
		m++;
	m = strchr (m, ' ');		/* past the channel */
	if (!m)
		return TRUE;
	while (*m == ' ')
		m++;
	end = strchr (m, ' ');
	if (!end)
		end = m + strlen (m);
	for (; m < end; m++)
		if (*m == '+' || *m == '-')
			return FALSE;
	return TRUE;
}

static gboolean
is_typing_notice (const char *line)
{
	const char *sp = strchr (line, ' ');
	const char *t = line[0] == '@' ? strstr (line, "+typing=") : NULL;

	return t && sp && t < sp;
}

static int
class_of (const char *line)
{
	static const char * const asks[] = {
		"CHATHISTORY", "MARKREAD", "METADATA", "MONITOR", "WATCH", "PERSISTENCE", "BOUNCER",
	};
	static const char * const books[] = { "WHO", "USERHOST", "USERIP", "ISON" };
	int len;
	const char *v = verb_of (line, &len);
	gsize i;

	if (verb_is (v, len, "PING") || verb_is (v, len, "PONG"))
		return Q_ALIVE;
	if (verb_is (v, len, "PRIVMSG") || verb_is (v, len, "NOTICE"))
		return Q_SAID;
	/* a typing notice is the program's, whatever is being typed */
	if (verb_is (v, len, "TAGMSG") && is_typing_notice (line))
		return Q_ASKS;
	if (typing)
		return Q_TYPED;
	for (i = 0; i < G_N_ELEMENTS (asks); i++)
		if (verb_is (v, len, asks[i]))
			return Q_ASKS;
	for (i = 0; i < G_N_ELEMENTS (books); i++)
		if (verb_is (v, len, books[i]))
			return Q_BOOKS;
	if (verb_is (v, len, "MODE") && mode_asks (v))
		return Q_BOOKS;
	return Q_DOES;
}

static int
base_cost (server *serv)
{
	return serv->have_message_tags ? 1000 : 2000;
}

static int
cost_of (server *serv, const char *line)
{
	const char *sp = strchr (line, ' ');

	return base_cost (serv) + (sp ? (int) strlen (sp) / 120 : 0) * 1000;
}

/* how far ahead of the server a line of this class may put us */
static int
limit_of (server *serv, int cls)
{
	if (cls >= Q_SAID)
		return WINDOW;
	return WINDOW - (cls == Q_DOES ? 1 : 2) * base_cost (serv);
}

static gboolean
unlimited (server *serv)
{
	bnc_kind k;

	if (!serv->end_of_motd)
		return TRUE;
	k = bouncer_kind (serv);
	return k == BNC_SOJU || k == BNC_ZNC;
}

static gboolean
names (const char *line, const char *chan)
{
	gsize n = strlen (chan);
	const char *p;

	for (p = line; n && (p = strchr (p, ' ')); )
	{
		p++;
		if (!g_ascii_strncasecmp (p, chan, n) && (p[n] == ' ' || p[n] == '\r' || p[n] == '\n' || !p[n]))
			return TRUE;
	}
	return FALSE;
}

/* the line to send next: of the best class there is, the oldest; of the
   program's questions, one about the tab in front before the others */
static GSList *
next_line (server *serv)
{
	GSList *l, *best = NULL;
	const char *front = serv->front_session && serv->front_session->channel[0] ? serv->front_session->channel : NULL;

	for (l = serv->outbound_queue; l; l = l->next)
		if (!best || ((char *) l->data)[0] > ((char *) best->data)[0])
			best = l;
	if (best && ((char *) best->data)[0] <= Q_ASKS && front)
		for (l = serv->outbound_queue; l; l = l->next)
			if (((char *) l->data)[0] == ((char *) best->data)[0] && names ((char *) l->data + 1, front))
				return l;
	return best;
}

static void
drop (server *serv, GSList *l)
{
	char *line = l->data;

	serv->sendq_len -= strlen (line + 1);
	serv->outbound_queue = g_slist_delete_link (serv->outbound_queue, l);
	g_free (line);
}

/* send what may go. Returns the ms until the next line may (0: none left) */
static int
run (server *serv)
{
	gboolean free_now = unlimited (serv);
	gboolean sent = FALSE;
	int wait = 0;
	GSList *l;

	while ((l = next_line (serv)))
	{
		char *line = l->data;
		int cls = line[0];
		gint64 now = g_get_monotonic_time () / 1000;

		if (serv->sendq_next < now)
			serv->sendq_next = now;
		if (!free_now && cls != Q_ALIVE && serv->sendq_next - now >= limit_of (serv, cls))
		{
			wait = (int) (serv->sendq_next - now - limit_of (serv, cls)) + 1;
			break;
		}
		if (!free_now)
			serv->sendq_next += cost_of (serv, line + 1);
		serv->outbound_queue = g_slist_remove_link (serv->outbound_queue, l);
		g_slist_free_1 (l);
		serv->sendq_len -= strlen (line + 1);
		server_send_real (serv, line + 1, strlen (line + 1));
		g_free (line);
		sent = TRUE;
	}
	if (sent || wait)
		fe_set_throttle (serv);
	return wait;
}

static int
timer (gpointer data)
{
	server *serv = data;
	int wait;

	if (!is_server (serv))
		return 0;
	serv->sendq_tag = 0;
	wait = run (serv);
	if (wait && !serv->sendq_tag)
		serv->sendq_tag = fe_timeout_add (wait, timer, serv);
	return 0;
}

int
sendq_add (server *serv, const char *buf, int len)
{
	char *line = g_malloc (len + 2);
	int vl, wait;
	const char *v;
	GSList *l, *next;

	memcpy (line + 1, buf, len);
	line[len + 1] = 0;
	line[0] = class_of (line + 1);
	v = verb_of (line + 1, &vl);

	if (line[0] <= Q_ASKS)
	{
		gboolean notice = is_typing_notice (line + 1);
		gboolean read = verb_is (v, vl, "MARKREAD");

		for (l = serv->outbound_queue; l; l = l->next)
		{
			char *q = l->data;
			int ql;
			const char *qv = verb_of (q + 1, &ql);

			if (q[0] != line[0])
				continue;
			/* asked already, and not yet sent */
			if (!strcmp (q + 1, line + 1))
			{
				g_free (line);
				return 1;
			}
			/* an older one this replaces: in its place in the queue */
			if (((notice && is_typing_notice (q + 1)) || (read && verb_is (qv, ql, "MARKREAD"))) &&
				 same_target (q + 1, line + 1))
			{
				serv->sendq_len += len - (int) strlen (q + 1);
				g_free (q);
				l->data = line;
				return 1;
			}
		}
	}
	/* the message is on its way: that it's being typed is no news any more */
	else if (line[0] == Q_SAID && verb_is (v, vl, "PRIVMSG"))
	{
		for (l = serv->outbound_queue; l; l = next)
		{
			char *q = l->data;

			next = l->next;
			if (q[0] == Q_ASKS && is_typing_notice (q + 1) && same_target (q + 1, line + 1))
				drop (serv, l);
		}
	}

	serv->outbound_queue = g_slist_append (serv->outbound_queue, line);
	serv->sendq_len += len;

	wait = run (serv);
	if (wait)
	{
		/* sooner than a timer set for a line that had longer to wait */
		if (serv->sendq_tag)
			fe_timeout_remove (serv->sendq_tag);
		serv->sendq_tag = fe_timeout_add (wait, timer, serv);
		fe_set_throttle (serv);		/* there's a queue now */
	}
	return 1;
}
