/* draft/metadata-2 (IRCv3): a key and value store the server keeps for every
   user and channel. We ask to be told about the keys we show (METADATA * SUB),
   keep what comes (METADATA messages on join and on change), and show a
   display name next to the nick in the user list. /metadata asks and sets. */

#include <string.h>
#include <stdlib.h>
#include <glib.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "fe.h"
#include "server.h"
#include "text.h"
#include "userlist.h"
#include "util.h"
#include "modes.h"
#include "metadata.h"

/* what we want to hear about, the ones we'd most like first (a server may
   allow only so many: max-subs) */
#define METADATA_KEYS "display-name avatar pronouns status homepage"
#define METADATA_NKEYS 5

/* per connection, beside what hexchat.h has */
typedef struct
{
	int max_keys;		/* the capability's max-keys (-1: it doesn't say) */
	int sub_quiet;		/* keys of our SUB the server hasn't answered for yet */
	int subs;			/* keys the server said it will tell us about (RPL_METADATASUBOK) */
	GPtrArray *asked;	/* whose /metadata was typed and isn't answered yet */
	gint64 sync_from;	/* people who joined, asked about (metadata_joined): since when... */
	int syncs;			/* ...and how many */
} meta_conn;

static GHashTable *conns;	/* server -> meta_conn */

static void
conn_free (gpointer p)
{
	meta_conn *c = p;

	g_ptr_array_free (c->asked, TRUE);
	g_free (c);
}

static meta_conn *
conn (server *serv)
{
	meta_conn *c;

	if (!conns)
		conns = g_hash_table_new_full (NULL, NULL, NULL, conn_free);
	c = g_hash_table_lookup (conns, serv);
	if (!c)
	{
		c = g_new0 (meta_conn, 1);
		c->max_keys = -1;
		c->asked = g_ptr_array_new_with_free_func (g_free);
		g_hash_table_insert (conns, serv, c);
	}
	return c;
}

/* which of the /metadata typed is about the target a `metadata` batch
   names first in its parameters; -1: none, the server sent it by itself
   (everyone's when a channel is joined) */
static int
asked_about (server *serv, const char *params)
{
	GPtrArray *asked = conn (serv)->asked;
	gsize len = params ? strcspn (params, " ") : 0;
	guint i;

	for (i = 0; len && i < asked->len; i++)
	{
		const char *t = asked->pdata[i];

		if (strlen (t) == len && !g_ascii_strncasecmp (t, params, len))
			return i;
	}
	return -1;
}

static gboolean
our_key (const char *key)
{
	char **keys = g_strsplit (METADATA_KEYS, " ", 0);
	gboolean ours = key && g_strv_contains ((const char * const *) keys, key);

	g_strfreev (keys);
	return ours;
}

void
metadata_cap_value (server *serv, const char *value)
{
	char **kv = g_strsplit (value ? value : "", ",", 0);
	int i;

	conn (serv)->max_keys = -1;
	for (i = 0; kv[i]; i++)
		if (g_str_has_prefix (kv[i], "max-keys="))
			conn (serv)->max_keys = atoi (kv[i] + 9);
	g_strfreev (kv);
}

void
metadata_subscribed (server *serv, int keys)
{
	meta_conn *c = conn (serv);
	gboolean first = c->subs == 0 && keys > 0;

	c->sub_quiet = MAX (c->sub_quiet - keys, 0);
	c->subs += keys;
	/* it keeps these keys: ours are set, on every network that does. A
	   server that lets us set none of our own (max-keys=0) isn't asked */
	if (!first || c->max_keys == 0)
		return;
	if (prefs.hex_irc_display_name[0])
	{
		serv->metadata_quiet++;
		tcp_sendf (serv, "METADATA * SET display-name :%s\r\n", prefs.hex_irc_display_name);
	}
	if (prefs.hex_irc_avatar[0])
	{
		serv->metadata_quiet++;
		tcp_sendf (serv, "METADATA * SET avatar :%s\r\n", prefs.hex_irc_avatar);
	}
}

void
metadata_unknown (server *serv, session *say_in)
{
	meta_conn *c = conn (serv);

	/* the capability said yes; the server that gets the command says no.
	   Nothing more is sent, and /metadata says why */
	serv->have_metadata = FALSE;
	c->subs = c->sub_quiet = 0;
	g_ptr_array_set_size (c->asked, 0);
	serv->metadata_asked = 0;
	serv->metadata_quiet = 0;
	if (say_in && is_session (say_in))
		PrintText (say_in, _("This server doesn't keep display names, avatars and the like.\n"));
}

gboolean
metadata_fail_quiet (server *serv, const char *code, const char *key)
{
	meta_conn *c = conn (serv);

	if (c->sub_quiet <= 0 || !our_key (key))
		return FALSE;
	/* the keys after this one weren't looked at */
	if (!g_ascii_strcasecmp (code, "TOO_MANY_SUBS"))
		c->sub_quiet = 0;
	else
		c->sub_quiet--;
	return TRUE;
}

static GHashTable *
table (server *serv, gboolean make)
{
	if (!serv->metadata && make)
		serv->metadata = g_hash_table_new_full (g_str_hash, g_str_equal, g_free,
															 (GDestroyNotify) g_hash_table_destroy);
	return serv->metadata;
}

static const char *
real_target (server *serv, const char *target)
{
	return !target || !strcmp (target, "*") ? serv->nick : target;
}

/* its row in every user list it's in is drawn again */
static void
rows_changed (server *serv, const char *nick)
{
	GSList *l;

	for (l = sess_list; l; l = l->next)
	{
		session *sess = l->data;
		struct User *user;

		if (sess->server != serv || sess->type != SESS_CHANNEL)
			continue;
		user = userlist_find (sess, (char *) nick);
		if (user)
			fe_userlist_rehash (sess, user);
	}
}

void
metadata_store (server *serv, const char *target, const char *key, const char *value)
{
	GHashTable *all, *keys;
	char *fold;
	const char *had;

	if (!key || !*key)
		return;
	target = real_target (serv, target);
	if (!target || !*target)
		return;
	all = table (serv, TRUE);
	fold = g_utf8_casefold (target, -1);
	keys = g_hash_table_lookup (all, fold);
	had = keys ? g_hash_table_lookup (keys, key) : NULL;
	if (!g_strcmp0 (had, value && *value ? value : NULL))
	{
		g_free (fold);
		return;
	}
	if (value && *value)
	{
		if (!keys)
		{
			keys = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
			g_hash_table_insert (all, g_strdup (fold), keys);
		}
		g_hash_table_replace (keys, g_strdup (key), g_strdup (value));
	}
	else if (keys)
		g_hash_table_remove (keys, key);
	g_free (fold);
	if (!strcmp (key, "display-name") && !is_channel (serv, (char *) target))
		rows_changed (serv, target);
}

const char *
metadata_get (server *serv, const char *target, const char *key)
{
	GHashTable *keys;
	char *fold;

	target = real_target (serv, target);
	if (!serv->metadata || !target || !key)
		return NULL;
	fold = g_utf8_casefold (target, -1);
	keys = g_hash_table_lookup (serv->metadata, fold);
	g_free (fold);
	return keys ? g_hash_table_lookup (keys, key) : NULL;
}

char *
metadata_display (server *serv, const char *nick)
{
	const char *name = metadata_get (serv, nick, "display-name");
	char *plain, *p, *out;

	if (!name)
		return NULL;
	/* it's someone else's text in our list: no codes, no line breaks */
	plain = strip_color (name, -1, STRIP_ALL);
	for (p = plain; *p; p++)
		if ((unsigned char) *p < 0x20 || *p == 0x7f)
			*p = ' ';
	g_strstrip (plain);
	if (!*plain || !g_utf8_validate (plain, -1, NULL) || !g_ascii_strcasecmp (plain, nick))
	{
		g_free (plain);
		return NULL;
	}
	out = g_utf8_substring (plain, 0, MIN (g_utf8_strlen (plain, -1), 40));
	g_free (plain);
	return out;
}

void
metadata_renamed (server *serv, const char *from, const char *to)
{
	char *old, *new;
	gpointer key, keys;

	if (!serv->metadata)
		return;
	old = g_utf8_casefold (from, -1);
	new = g_utf8_casefold (to, -1);
	if (strcmp (old, new) && g_hash_table_lookup_extended (serv->metadata, old, &key, &keys))
	{
		g_hash_table_steal (serv->metadata, old);
		g_free (key);
		g_hash_table_replace (serv->metadata, new, keys);
		new = NULL;
	}
	g_free (old);
	g_free (new);
}

/* someone joined a channel we're in. A server tells what the people in a
   channel have set when we join it, and what they change; not always what
   someone who comes later had set already (Ergo). Asked for, unless it's
   known from another channel; a crowd arriving at once isn't asked about
   one by one */
void
metadata_joined (server *serv, const char *nick)
{
	meta_conn *c;
	char *fold;
	gboolean known;
	gint64 now = g_get_monotonic_time ();

	if (!serv->have_metadata || !serv->metadata_subbed || !serv->end_of_motd || serv->line_is_history)
		return;
	/* only where the server said it will tell us about these keys: one that
	   knows none of them has nothing to say about who joins either */
	if (conn (serv)->subs <= 0)
		return;
	fold = g_utf8_casefold (nick, -1);
	known = serv->metadata && g_hash_table_contains (serv->metadata, fold);
	g_free (fold);
	if (known)
		return;
	c = conn (serv);
	if (now - c->sync_from > 10 * G_USEC_PER_SEC)
	{
		c->sync_from = now;
		c->syncs = 0;
	}
	if (c->syncs++ < 4)
		tcp_sendf (serv, "METADATA %s SYNC\r\n", nick);
}

void
metadata_gone (server *serv, const char *nick)
{
	char *fold;

	if (!serv->metadata || !serv->p_cmp (nick, serv->nick))
		return;
	fold = g_utf8_casefold (nick, -1);
	g_hash_table_remove (serv->metadata, fold);
	g_free (fold);
}

void
metadata_reset (server *serv)
{
	g_clear_pointer (&serv->metadata, g_hash_table_destroy);
	serv->have_metadata = FALSE;
	serv->metadata_subbed = FALSE;
	serv->metadata_quiet = 0;
	serv->metadata_asked = 0;
	if (conns)
		g_hash_table_remove (conns, serv);
}

void
metadata_subscribe (server *serv)
{
	if (!serv->have_metadata || !serv->have_batch || serv->metadata_subbed)
		return;
	serv->metadata_subbed = TRUE;
	/* a server may know only keys of its own (soju: pinned and muted
	   channels): its "no such key" to each of ours isn't news */
	conn (serv)->sub_quiet = METADATA_NKEYS;
	/* what we have to say about ourselves is set once it answers that it
	   keeps these (metadata_subscribed): a capability alone is no promise */
	tcp_sendf (serv, "METADATA * SUB " METADATA_KEYS "\r\n");
}

void
metadata_answer (server *serv, const char *target, const char *key, const char *value, time_t stamp,
					  gboolean batched, const char *batch_params, gboolean to_us)
{
	const char *who = real_target (serv, target);
	gboolean mine = !serv->p_cmp (who, serv->nick);

	metadata_store (serv, target, key, value);
	/* in a batch: said if it's the list someone typed /metadata for, and
	   about them. A server may send what everyone in a channel has set the
	   same way when it's joined (Ergo): kept, not said */
	if (batched)
	{
		gsize len = batch_params ? strcspn (batch_params, " ") : 0;

		if (asked_about (serv, batch_params) < 0 || strlen (who) != len ||
			 g_ascii_strncasecmp (who, batch_params, len))
			return;
	}
	/* on its own and not addressed to us: someone changed theirs (Ergo
	   tells it this way) */
	else if (!to_us)
		return;
	else if (mine && serv->metadata_quiet > 0)
	{
		serv->metadata_quiet--;
		return;
	}
	if (value && *value)
		PrintTextTimeStampf (serv->server_session, stamp, "\00323*\017\t%s \00314%s:\017 %s\n", who, key, value);
	else
		PrintTextTimeStampf (serv->server_session, stamp, _("\00323*\017\t%s has no %s set.\n"), who, key);
}

void
metadata_batch_end (server *serv, session *asker, const char *target, int n)
{
	int i = asked_about (serv, target);

	if (i < 0)
		return;
	g_ptr_array_remove_index (conn (serv)->asked, i);
	serv->metadata_asked = MAX (serv->metadata_asked - 1, 0);
	/* an answer with nothing in it is still an answer */
	if (n == 0)
		PrintTextf (asker && is_session (asker) ? asker : serv->server_session,
						_("\00323*\017\t%s has set nothing.\n"), real_target (serv, target));
}

typedef struct
{
	server *serv;
	char *target;
} sync_later;

static int
sync_now (gpointer data)
{
	sync_later *s = data;

	if (is_server (s->serv) && s->serv->connected && s->serv->have_metadata)
		tcp_sendf (s->serv, "METADATA %s SYNC\r\n", s->target);
	g_free (s->target);
	g_free (s);
	return 0;
}

void
metadata_sync_later (server *serv, const char *target, int secs)
{
	sync_later *s;

	if (!target || !*target)
		return;
	s = g_new0 (sync_later, 1);
	s->serv = serv;
	s->target = g_strdup (target);
	fe_timeout_add (CLAMP (secs, 1, 600) * 1000, sync_now, s);
}

static gboolean
have_it (session *sess)
{
	if (sess->server->have_metadata)
		return TRUE;
	PrintText (sess, _("This server doesn't keep display names, avatars and the like.\n"));
	return FALSE;
}

int
metadata_set_own (session *sess, const char *key, const char *value)
{
	if (!have_it (sess))
		return TRUE;
	if (value && *value)
		tcp_sendf (sess->server, "METADATA * SET %s :%s\r\n", key, value);
	else
		tcp_sendf (sess->server, "METADATA * SET %s\r\n", key);
	return TRUE;
}

/* /metadata for target was typed: its answer, a batch, is to be said */
static void
asking (server *serv, const char *target)
{
	GPtrArray *asked = conn (serv)->asked;

	/* a server that never answers doesn't make this grow */
	if (asked->len >= 16)
		g_ptr_array_remove_index (asked, 0);
	g_ptr_array_add (asked, g_strdup (real_target (serv, target)));
	serv->metadata_asked = asked->len;
}

/* /metadata [<nick|#channel>] [set <key> <text> | unset <key> | get <key>... | clear] */
int
metadata_command (session *sess, char *word[], char *word_eol[])
{
	server *serv = sess->server;
	const char *target = "*", *verb;
	int i = 2;

	if (!have_it (sess))
		return TRUE;
	/* whose: a nick or channel first, unless it's one of our words */
	if (*word[2] && g_ascii_strcasecmp (word[2], "set") && g_ascii_strcasecmp (word[2], "unset") &&
		 g_ascii_strcasecmp (word[2], "get") && g_ascii_strcasecmp (word[2], "clear") &&
		 g_ascii_strcasecmp (word[2], "list"))
	{
		target = word[2];
		i = 3;
	}
	verb = word[i];
	if (!*verb || !g_ascii_strcasecmp (verb, "list"))
	{
		asking (serv, target);
		tcp_sendf (serv, "METADATA %s LIST\r\n", target);
	}
	else if (!g_ascii_strcasecmp (verb, "get"))
	{
		if (!*word[i + 1])
			return FALSE;
		asking (serv, target);
		tcp_sendf (serv, "METADATA %s GET %s\r\n", target, word_eol[i + 1]);
	}
	else if (!g_ascii_strcasecmp (verb, "set"))
	{
		if (!*word[i + 1] || !*word_eol[i + 2])
			return FALSE;
		tcp_sendf (serv, "METADATA %s SET %s :%s\r\n", target, word[i + 1], word_eol[i + 2]);
	}
	else if (!g_ascii_strcasecmp (verb, "unset"))
	{
		if (!*word[i + 1])
			return FALSE;
		tcp_sendf (serv, "METADATA %s SET %s\r\n", target, word[i + 1]);
	}
	else if (!g_ascii_strcasecmp (verb, "clear"))
		tcp_sendf (serv, "METADATA %s CLEAR\r\n", target);
	else
		return FALSE;
	return TRUE;
}
