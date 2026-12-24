/* labeled-response (IRCv3): a command typed in a tab goes out as
   "@label=7 WHOIS bob", the server puts label=7 on its answer (one line, a
   batch of them, or ACK for none), and the answer is shown in that tab, not
   in the server's. Errors too: "No such nick" lands where it was asked. */

#include <string.h>
#include <stdlib.h>
#include <glib.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "label.h"

/* answers still out, per connection; the oldest is forgotten first (a server
   may never answer: a WHOIS lost in a netsplit) */
#define LABELS 64

struct label_slot
{
	unsigned int id;		/* 0: free */
	session *sess;
};

static session *asker;
static server *asker_serv;	/* not asker->server: the tab may be closed by its own command */

session *
label_asking (session *sess)
{
	session *was = asker;

	asker = sess;
	asker_serv = sess ? sess->server : NULL;
	return was;
}

/* commands whose answer isn't for a tab: messages (they're shown where
   they're said), the connection's own housekeeping */
static gboolean
unlabelled (const char *buf, int len)
{
	static const char * const verbs[] = {
		"PRIVMSG", "NOTICE", "TAGMSG", "PING", "PONG", "CAP", "AUTHENTICATE",
		"QUIT", "BATCH", "PASS", "USER", "MARKREAD", "CHATHISTORY",
	};
	gsize i;

	for (i = 0; i < G_N_ELEMENTS (verbs); i++)
	{
		int n = strlen (verbs[i]);

		if (len >= n && !g_ascii_strncasecmp (buf, verbs[i], n) &&
			 (len == n || buf[n] == ' ' || buf[n] == '\r' || buf[n] == '\n'))
			return TRUE;
	}
	return FALSE;
}

char *
label_line (server *serv, const char *buf, int *len)
{
	struct label_slot *slots;
	char *out;
	unsigned int id;

	if (!asker || asker_serv != serv || !serv->have_labels || !serv->have_batch ||
		 !prefs.hex_irc_answers_here)
		return NULL;
	/* the server's own tab is where answers go anyway */
	if (asker == serv->server_session)
		return NULL;
	if (*len < 1 || buf[0] == '@' || buf[0] == ':' || unlabelled (buf, *len))
		return NULL;

	if (!serv->labels)
		serv->labels = g_new0 (struct label_slot, LABELS);
	slots = serv->labels;
	id = ++serv->label_next;
	if (!id)
		id = ++serv->label_next;
	slots[id % LABELS].id = id;
	slots[id % LABELS].sess = asker;

	out = g_strdup_printf ("@label=%u %.*s", id, *len, buf);
	*len = strlen (out);
	return out;
}

session *
label_take (server *serv, const char *label)
{
	struct label_slot *slots = serv->labels;
	unsigned int id;
	session *sess;

	if (!slots || !label)
		return NULL;
	id = (unsigned int) strtoul (label, NULL, 10);
	if (!id || slots[id % LABELS].id != id)
		return NULL;
	sess = slots[id % LABELS].sess;
	slots[id % LABELS].id = 0;
	return is_session (sess) && sess->server == serv ? sess : NULL;
}

session *
label_redirect (session *sess)
{
	server *serv = sess ? sess->server : NULL;

	if (!serv || !serv->label_sess || sess != serv->server_session)
		return sess;
	/* the first channel may have taken the server's tab (no tab of its own
	   for the server): what's printed there may be the channel's, and stays */
	if (sess->type != SESS_SERVER)
		return sess;
	return is_session (serv->label_sess) ? serv->label_sess : sess;
}

void
label_reset (server *serv)
{
	g_clear_pointer (&serv->labels, g_free);
	serv->label_sess = NULL;
	serv->have_labels = FALSE;
}
