/* History the server replays (CHATHISTORY), fitted to what is shown.

   Repeats. History is asked "after the newest line here", by its time in
   whole seconds: a server that keeps milliseconds sends that line again, and
   the others of its second. A message whose msgid is known, or that is one
   of the lines printed in the second the page was asked from, is here
   already and isn't shown twice.

   Runs. Joins, parts and quits one after another are one line where they
   come live ("→ alice, bob joined · ← carol left", the frontend's doing).
   In a page that goes on top the frontend has no line to grow, so the run is
   put together here and printed when something else follows. */

#include <string.h>
#include <glib.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "text.h"
#include "util.h"
#include "proto-irc.h"
#include "batch.h"
#include "replay.h"

/* ---- repeats ---- */

/* the last lines said in a tab: enough for a busy second */
#define RECENT 48

typedef struct
{
	time_t at;
	unsigned int page;	/* the history page that brought it (0: it came live) */
	char *text;
} recent_line;

typedef struct
{
	recent_line lines[RECENT];
	int next;
} recent;

static GHashTable *recents;	/* session -> recent */

static void
recent_free (gpointer p)
{
	recent *r = p;
	int i;

	for (i = 0; i < RECENT; i++)
		g_free (r->lines[i].text);
	g_free (r);
}

void
replay_note (session *sess, const char *text, time_t stamp)
{
	recent *r;
	recent_line *l;

	if (sess->type != SESS_CHANNEL && sess->type != SESS_DIALOG)
		return;
	/* someone on the left, what they said on the right */
	if (!strchr (text, '\t'))
		return;
	if (!recents)
		recents = g_hash_table_new_full (NULL, NULL, NULL, recent_free);
	r = g_hash_table_lookup (recents, sess);
	if (!r)
		g_hash_table_insert (recents, sess, (r = g_new0 (recent, 1)));
	l = &r->lines[r->next];
	r->next = (r->next + 1) % RECENT;
	g_free (l->text);
	l->text = g_strdup (text);
	l->at = stamp ? stamp : time (NULL);
	l->page = sess->server && sess->server->line_is_history ? sess->history_page_serial : 0;
}

gboolean
replay_have (session *sess, const char *msgid, const char *nick, const char *text, time_t when)
{
	recent *r;
	char *plain;
	gboolean have = FALSE;
	int i;

	if (msgid && *msgid && reply_lookup (sess, msgid))
		return TRUE;
	/* only in the second the page was asked from: that's where the server
	   and we may disagree about what "after" is */
	if (!when || when != sess->history_page_from || !recents)
		return FALSE;
	r = g_hash_table_lookup (recents, sess);
	if (!r)
		return FALSE;
	plain = strip_color (text, -1, STRIP_ALL);
	for (i = 0; i < RECENT && !have; i++)
	{
		recent_line *l = &r->lines[i];
		char *shown;

		/* not what this very page brought: two people may say "ok" at once */
		if (!l->text || l->at != when || (l->page && l->page == sess->history_page_serial))
			continue;
		shown = g_strchomp (strip_color (l->text, -1, STRIP_ALL));
		if (g_str_has_suffix (shown, plain) && strstr (shown, nick))
		{
			/* it answers for one repeat, not for everyone saying the same */
			g_clear_pointer (&l->text, g_free);
			have = TRUE;
		}
		g_free (shown);
	}
	g_free (plain);
	return have;
}

static void run_drop (session *sess);

void
replay_forget (session *sess)
{
	if (recents)
		g_hash_table_remove (recents, sess);
	/* a run waiting to be printed there has nowhere to go */
	run_drop (sess);
}

/* ---- runs of joins and parts on top ---- */

static struct
{
	session *sess;
	GPtrArray *joined, *left;
	int n;				/* events in it */
	char *last;			/* whose the last one was */
	/* the first, as it would be printed alone */
	int event;
	char *arg[4];
	time_t when;
} run;

static void
run_drop (session *sess)
{
	int i;

	if (!run.sess || run.sess != sess)
		return;
	g_ptr_array_free (run.joined, TRUE);
	g_ptr_array_free (run.left, TRUE);
	g_free (run.last);
	for (i = 0; i < 4; i++)
		g_free (run.arg[i]);
	memset (&run, 0, sizeof run);
}

static gboolean
drop (GPtrArray *a, const char *nick)
{
	guint i;

	for (i = 0; i < a->len; i++)
		if (!g_ascii_strcasecmp (a->pdata[i], nick))
		{
			g_ptr_array_remove_index (a, i);
			return TRUE;
		}
	return FALSE;
}

static void
names (GString *s, GPtrArray *a)
{
	guint i, shown = MIN (a->len, 12);

	for (i = 0; i < shown; i++)
		g_string_append_printf (s, "%s%s", i ? ", " : "", (char *) a->pdata[i]);
	if (a->len > shown)
		g_string_append_printf (s, " and %u more", a->len - shown);
}

void
replay_older_coming (session *sess, int kind, const char *nick, int event,
							const char *a, const char *b, const char *c, const char *d, time_t when)
{
	if (run.sess && run.sess != sess)
		replay_older_flush ();
	if (!run.sess)
	{
		run.sess = sess;
		run.joined = g_ptr_array_new_with_free_func (g_free);
		run.left = g_ptr_array_new_with_free_func (g_free);
		run.event = event;
		run.arg[0] = g_strdup (a);
		run.arg[1] = g_strdup (b);
		run.arg[2] = g_strdup (c);
		run.arg[3] = g_strdup (d);
		run.when = when;
	}
	run.n++;
	g_free (run.last);
	run.last = g_strdup (nick);
	/* as the frontends fold live ones: who came and left again is neither */
	if (kind == 0)
	{
		drop (run.left, nick);
		drop (run.joined, nick);
		g_ptr_array_add (run.joined, g_strdup (nick));
	}
	else if (!drop (run.joined, nick))
	{
		drop (run.left, nick);
		g_ptr_array_add (run.left, g_strdup (nick));
	}
}

void
replay_older_flush (void)
{
	session *sess = run.sess;
	GPtrArray *joined = run.joined, *left = run.left;
	char *last = run.last, *arg[4];
	int n = run.n, event = run.event, i;
	time_t when = run.when;

	if (!sess)
		return;
	/* emptied first: printing comes back here */
	memcpy (arg, run.arg, sizeof arg);
	memset (&run, 0, sizeof run);

	if (is_session (sess) && sess->server)
	{
		server *serv = sess->server;
		gboolean was_history = serv->line_is_history, was_older = serv->line_is_older;

		/* the page may be over by now: it's still a line of it */
		serv->line_is_history = serv->line_is_older = TRUE;
		if (n == 1)
			text_emit (event, sess, arg[0], arg[1], arg[2], arg[3], when);
		else
		{
			GString *s = g_string_new ("*\t");

			if (joined->len)
			{
				g_string_append (s, "\00303\342\206\222\017 ");
				names (s, joined);
				g_string_append (s, " joined");
			}
			if (left->len)
			{
				g_string_append (s, joined->len ? " \00314\302\267\017 \00305\342\206\220\017 " : "\00305\342\206\220\017 ");
				names (s, left);
				g_string_append (s, " left");
			}
			if (!joined->len && !left->len)
				g_string_append_printf (s, "\00314%s came and went", last);
			g_string_append_c (s, '\n');
			PrintTextTimeStamp (sess, s->str, when);
			g_string_free (s, TRUE);
		}
		serv->line_is_history = was_history;
		serv->line_is_older = was_older;
	}
	g_ptr_array_free (joined, TRUE);
	g_ptr_array_free (left, TRUE);
	g_free (last);
	for (i = 0; i < 4; i++)
		g_free (arg[i]);
}
