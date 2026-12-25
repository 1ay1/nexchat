/* nexchat — the frontend the core calls (fe.h), in C, for every UI.
 *
 * Each fe_* forwards what changed through bridge.h (nx_ui_*); none of them
 * draws. The nx_core_* functions at the bottom are the other direction, the
 * UI asking the core. The start and the end are ../runtime/main.c.
 */

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"
#include "../../common/cfgfiles.h"
#include "../../common/outbound.h"
#include "../../common/util.h"
#include "../../common/fe.h"
#include "../../common/sending.h"
#include "../../common/text.h"
#include "../../common/url.h"
#include "../../common/userlist.h"
#include "../../common/nickcomp.h"
#include "../../common/server.h"
#include "../../common/servlist.h"
#include "../../common/plugin.h"
#include "../../common/batch.h"
#include "../../common/metadata.h"
#include "../../common/dcc.h"

#include "bridge.h"
#include "bridge-bnc.h"
#include "glue.h"

extern const struct prefs vars[];	/* cfgfiles.c */

/* tools.c */
void mentions_session_gone (session *sess);
void ban_session_gone (session *sess);

/* ── the command line ──────────────────────────────────────────────── */

static char *arg_cfgdir = NULL;
static gint arg_show_autoload = 0;
static gint arg_show_config = 0;
static gint arg_show_version = 0;
static gint arg_tui = 0;
static gint arg_minimize = 0;

static const GOptionEntry gopt_entries[] =
{
 {"no-auto",	'a', 0, G_OPTION_ARG_NONE,	&arg_dont_autoconnect, N_("Don't auto connect to servers"), NULL},
 {"cfgdir",	'd', 0, G_OPTION_ARG_STRING,	&arg_cfgdir, N_("Use a different config directory"), "PATH"},
 {"no-plugins",	'n', 0, G_OPTION_ARG_NONE,	&arg_skip_plugins, N_("Don't auto load any plugins"), NULL},
 {"plugindir",	'p', 0, G_OPTION_ARG_NONE,	&arg_show_autoload, N_("Show plugin/script auto-load directory"), NULL},
 {"configdir",	'u', 0, G_OPTION_ARG_NONE,	&arg_show_config, N_("Show user config directory"), NULL},
 {"tui",	 0,  0, G_OPTION_ARG_NONE,	&arg_tui, N_("Run in the terminal"), NULL},
 {"url",	 0,  G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING,	&arg_url, N_("Open an irc://server:port/channel URL"), "URL"},
 {"command",	'c', 0, G_OPTION_ARG_STRING,	&arg_command, N_("Execute command:"), "COMMAND"},
#if defined(USE_DBUS) || defined(WIN32)
 {"existing",	'e', 0, G_OPTION_ARG_NONE,	&arg_existing, N_("Open URL or execute command in an existing nexchat"), NULL},
#endif
 /* HexChat's, so an old autostart entry still starts */
 {"minimize",	 0,  G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT,	&arg_minimize, NULL, NULL},
 {"version",	'v', 0, G_OPTION_ARG_NONE,	&arg_show_version, N_("Show version information"), NULL},
 {G_OPTION_REMAINING, '\0', 0, G_OPTION_ARG_STRING_ARRAY, &arg_urls, N_("Open an irc://server:port/channel?key URL"), "URL"},
 {NULL}
};

int
fe_args (int argc, char *argv[])
{
	GError *error = NULL;
	GOptionContext *context;

	char *locale = nx_fe_setup ();

#ifdef ENABLE_NLS
	bindtextdomain (GETTEXT_PACKAGE, locale ? locale : LOCALEDIR);
	bind_textdomain_codeset (GETTEXT_PACKAGE, "UTF-8");
	textdomain (GETTEXT_PACKAGE);
#endif
	g_free (locale);

	context = g_option_context_new (NULL);
	g_option_context_add_main_entries (context, gopt_entries, GETTEXT_PACKAGE);
	g_option_context_parse (context, &argc, &argv, &error);
	if (error)
	{
		if (error->message)
			fprintf (stderr, "%s\n", error->message);
		return 1;
	}
	g_option_context_free (context);

	if (arg_show_version)
	{
		printf (PACKAGE_NAME " " PACKAGE_VERSION "\n");
		return 0;
	}
	if (arg_show_autoload)
	{
#ifdef USE_PLUGIN
		printf ("%s\n", plugin_get_libdir ());
		return 0;
#else
		printf (PACKAGE_NAME " was built without plugin support\n");
		return 1;
#endif
	}
	if (arg_show_config)
	{
		printf ("%s\n", get_xdir ());
		return 0;
	}
	if (arg_cfgdir)
	{
		g_free (xdir);
		xdir = g_strdup (arg_cfgdir);
		if (xdir[0] && xdir[strlen (xdir) - 1] == '/')
			xdir[strlen (xdir) - 1] = 0;
		g_free (arg_cfgdir);
	}
	return nx_fe_args_done (arg_tui, argc, argv);
}

/* ── timers and sockets: GLib's, as every frontend ─────────────────── */

int
fe_timeout_add (int interval, void *callback, void *userdata)
{
	return g_timeout_add (interval, (GSourceFunc) callback, userdata);
}

int
fe_timeout_add_seconds (int interval, void *callback, void *userdata)
{
	return g_timeout_add_seconds (interval, (GSourceFunc) callback, userdata);
}

void
fe_timeout_remove (int tag)
{
	g_source_remove (tag);
}

void
fe_input_remove (int tag)
{
	g_source_remove (tag);
}

int
fe_input_add (int sok, int flags, void *func, void *data)
{
	int tag, type = 0;
	GIOChannel *channel;

#ifdef G_OS_WIN32
	if (flags & FIA_FD)
		channel = g_io_channel_win32_new_fd (sok);
	else
		channel = g_io_channel_win32_new_socket (sok);
#else
	channel = g_io_channel_unix_new (sok);
#endif
	if (flags & FIA_READ)
		type |= G_IO_IN | G_IO_HUP | G_IO_ERR;
	if (flags & FIA_WRITE)
		type |= G_IO_OUT | G_IO_ERR;
	if (flags & FIA_EX)
		type |= G_IO_PRI;
	tag = g_io_add_watch (channel, type, (GIOFunc) func, data);
	g_io_channel_unref (channel);
	return tag;
}

void
fe_idle_add (void *func, void *data)
{
	g_idle_add (func, data);
}

/* ── sessions → buffers ────────────────────────────────────────────── */

static int
buf_kind (session *sess)
{
	switch (sess->type)
	{
	case SESS_SERVER:  return NX_BUF_SERVER;
	case SESS_CHANNEL: return NX_BUF_CHANNEL;
	case SESS_DIALOG:  return NX_BUF_QUERY;
	default:           return NX_BUF_OTHER;
	}
}

static const char *
buf_name (session *sess)
{
	if (sess->type == SESS_SERVER)
		return server_get_network (sess->server, TRUE);
	return sess->channel[0] ? sess->channel : server_get_network (sess->server, TRUE);
}

static void
focus_sess (session *sess)
{
	gboolean changed = sess != current_tab;

	current_sess = sess;
	current_tab = sess;
	sess->server->front_session = sess;
	if (sess->server->server_session == NULL || sess->server->server_session->type != SESS_SERVER)
		sess->server->server_session = sess;
	/* read: its activity clears, as when a tab is clicked */
	sess->tab_state = TAB_STATE_NONE;
	sess->unread = sess->unread_hilight = 0;
	lastact_update (sess);
	nx_ui_buffer_focus ((nx_key) sess);
	nx_ui_buffer_activity ((nx_key) sess, NX_ACT_NONE);
	/* what HexChat tells plugins when a tab comes to the front: scripts hook
	   it, and the notifications about this tab are taken down by it */
	if (changed)
		plugin_emit_dummy_print (sess, "Focus Tab");
}

void
fe_new_server (struct server *serv)
{
	nx_ui_network_new ((nx_key) serv, server_get_network (serv, TRUE));
	ui_dirty ();
}

void
fe_new_window (struct session *sess, int focus)
{
	if (!sess->server->front_session)
		sess->server->front_session = sess;
	if (!sess->server->server_session)
		sess->server->server_session = sess;

	/* the GUI's rule (maingui.c): focus the new tab on the first one, or
	   when asked and gui_tab_newtofront is "only asked" (2), or always (1) */
	const int want = !current_tab
		|| (prefs.hex_gui_tab_newtofront == 2 && focus)
		|| prefs.hex_gui_tab_newtofront == 1;

	nx_ui_buffer_new ((nx_key) sess, (nx_key) sess->server, buf_kind (sess), buf_name (sess), want);
	if (want)
		focus_sess (sess);
	if (sess->type == SESS_CHANNEL)
		nx_ui_buffer_joined ((nx_key) sess, 1);
	ui_dirty ();
}

void
fe_close_window (struct session *sess)
{
	/* the GUI closes the tab, and the tab's destroy tells the core */
	session_free (sess);
}

void
fe_session_callback (struct session *sess)
{
	/* the core is freeing sess: forget it */
	mentions_session_gone (sess);
	ban_session_gone (sess);
	nx_ui_buffer_free ((nx_key) sess);
	if (current_tab == sess)
		current_tab = NULL;
	ui_dirty ();
}

void
fe_server_callback (struct server *serv)
{
	nx_ui_network_free ((nx_key) serv);
	ui_dirty ();
}

void
fe_ctrl_gui (session *sess, fe_gui_action action, int arg)
{
	switch (action)
	{
	case FE_GUI_FOCUS:
	case FE_GUI_SHOW:
		focus_sess (sess);
		nx_ui_window (1);
		break;
	case FE_GUI_HIDE:
		nx_ui_window (0);
		break;
	case FE_GUI_FLASH:
		fe_flash_window (sess);
		break;
	case FE_GUI_COLOR:
		fe_set_tab_color (sess, arg);
		break;
	case FE_GUI_MENU:		/* /GUI MENU TOGGLE (F9): the menu bar, there or not */
		prefs.hex_gui_hide_menu = !prefs.hex_gui_hide_menu;
		break;
	default:
		break;
	}
	ui_dirty ();
}

int
fe_gui_info (session *sess, int info_type)
{
	if (info_type == 0)		/* window status: active while the terminal has focus */
		return nx_ui_hidden () ? 2 : nx_ui_focused () ? 1 : 0;
	return -1;
}

void *
fe_gui_info_ptr (session *sess, int info_type)
{
	return NULL;
}

void
fe_set_tab_color (struct session *sess, tabcolor col)
{
	int act = NX_ACT_NONE;
	switch (col & ~FE_COLOR_ALLFLAGS)
	{
	case FE_COLOR_NEW_DATA:    act = NX_ACT_DATA; break;
	case FE_COLOR_NEW_MSG:     act = NX_ACT_MSG; break;
	case FE_COLOR_NEW_HILIGHT: act = NX_ACT_HILIGHT; break;
	}
	if (sess == current_tab)
		act = NX_ACT_NONE;
	nx_ui_buffer_activity ((nx_key) sess, act);
	ui_dirty ();
}

void
fe_set_channel (struct session *sess)
{
	nx_ui_buffer_rename ((nx_key) sess, buf_name (sess));
	ui_dirty ();
}

void
fe_set_title (struct session *sess)
{
	ui_dirty ();
}

void
fe_set_nonchannel (struct session *sess, int state)
{
	if (sess->type == SESS_CHANNEL)
		nx_ui_buffer_joined ((nx_key) sess, state);
	ui_dirty ();
}

void
fe_clear_channel (struct session *sess)
{
	nx_ui_buffer_topic ((nx_key) sess, "");
	nx_ui_buffer_modes ((nx_key) sess, "");
	nx_ui_users_clear ((nx_key) sess);
	if (sess->type == SESS_CHANNEL)
		nx_ui_buffer_joined ((nx_key) sess, 0);
	ui_dirty ();
}

void
fe_set_topic (struct session *sess, char *topic, char *stripped_topic)
{
	nx_ui_buffer_topic ((nx_key) sess, topic ? topic : "");
	ui_dirty ();
}

static void
update_modes (session *sess)
{
	nx_ui_buffer_modes ((nx_key) sess, sess->current_modes ? sess->current_modes : "");
	ui_dirty ();
}

void
fe_update_mode_buttons (struct session *sess, char mode, char sign)
{
	update_modes (sess);
}

void
fe_update_channel_key (struct session *sess)
{
	update_modes (sess);
}

void
fe_update_channel_limit (struct session *sess)
{
	update_modes (sess);
}

void
fe_typing_changed (session *sess)
{
	char *t = typing_text (sess);
	nx_ui_buffer_typing ((nx_key) sess, t ? t : "");
	g_free (t);
	ui_dirty ();
}

/* ── text ──────────────────────────────────────────────────────────── */

/* what a bot says is marked after its name, as in the user list: "oscar
   bot". On the screen only: logs and scrollback keep the line as it is.
   NULL: not a bot's line (text_event_bot), or its name isn't on the left */
static char *
bot_marked (const char *text)
{
	const char *tab, *at = NULL, *p;
	gsize n;

	if (!text_event_bot || !(tab = strchr (text, '\t')))
		return NULL;
	n = strlen (text_event_bot);
	for (p = text; n && p + n <= tab; p++)
		if (!strncmp (p, text_event_bot, n))
			at = p + n;
	if (!at)
		return NULL;
	return g_strdup_printf ("%.*s\017\00314 bot\017%s", (int) (at - text), text, at);
}

void
fe_print_text (struct session *sess, char *text, time_t stamp, gboolean no_activity)
{
	/* the core may print several lines in one call */
	char *marked = bot_marked (text);
	char *start = marked ? marked : text, *nl;
	/* what kind of line: a message, our own, an action, a notice, a
	   highlight, or something that happened (bits, bridge.h NX_LINE_*) */
	int kind = 0;
	switch (text_event_now)
	{
	case XP_TE_CHANMSG: case XP_TE_PRIVMSG: case XP_TE_DPRIVMSG: kind = NX_LINE_MSG; break;
	case XP_TE_HCHANMSG: kind = NX_LINE_MSG | NX_LINE_HILIGHT; break;
	case XP_TE_UCHANMSG: case XP_TE_MSGSEND: kind = NX_LINE_OWN; break;
	case XP_TE_CHANACTION: case XP_TE_PRIVACTION: case XP_TE_DPRIVACTION: kind = NX_LINE_ACTION; break;
	case XP_TE_HCHANACTION: kind = NX_LINE_ACTION | NX_LINE_HILIGHT; break;
	case XP_TE_UACTION: kind = NX_LINE_ACTION | NX_LINE_OWN; break;
	case XP_TE_CHANNOTICE: case XP_TE_NOTICE: case XP_TE_NOTICESEND: kind = NX_LINE_NOTICE; break;
	default: kind = 0;
	}
	(void) no_activity;

	while ((nl = strchr (start, '\n')))
	{
		*nl = 0;
		nx_ui_print ((nx_key) sess, start, stamp ? stamp : time (NULL), kind);
		*nl = '\n';
		start = nl + 1;
	}
	if (*start)
		nx_ui_print ((nx_key) sess, start, stamp ? stamp : time (NULL), kind);
	g_free (marked);

	if (!no_activity)
	{
		if (sess == current_tab)
			fe_set_tab_color (sess, FE_COLOR_NONE);
		else if (sess->tab_state & TAB_STATE_NEW_HILIGHT)
			fe_set_tab_color (sess, FE_COLOR_NEW_HILIGHT);
		else if (sess->tab_state & TAB_STATE_NEW_MSG)
			fe_set_tab_color (sess, FE_COLOR_NEW_MSG);
		else
			fe_set_tab_color (sess, FE_COLOR_NEW_DATA);
	}
	ui_dirty ();
}

void
fe_text_clear (struct session *sess, int lines)
{
	nx_ui_clear ((nx_key) sess, lines);
	ui_dirty ();
}

void
fe_print_older (struct session *sess, char *text, time_t stamp)
{
	char *marked = bot_marked (text);
	char *start = marked ? marked : text, *nl;

	while ((nl = strchr (start, '\n')))
	{
		*nl = 0;
		nx_ui_print_older ((nx_key) sess, start, stamp);
		*nl = '\n';
		start = nl + 1;
	}
	if (*start)
		nx_ui_print_older ((nx_key) sess, start, stamp);
	g_free (marked);
}

void
fe_history_older_done (struct session *sess, int n)
{
	nx_ui_older_done ((nx_key) sess, n);
	ui_dirty ();
}

gboolean
fe_print_joinpart (struct session *sess, int kind, const char *nick, time_t stamp)
{
	if (!nx_ui_joinpart ((nx_key) sess, kind, nick, stamp ? stamp : time (NULL)))
		return FALSE;
	ui_dirty ();
	return TRUE;
}

gboolean
fe_reply_pick (struct session *sess, const char *msgid)
{
	nx_ui_reply_pick ((nx_key) sess, msgid);
	ui_dirty ();
	return TRUE;
}

gboolean
fe_react (struct session *sess, const char *line, const char *summary)
{
	char *plain = line ? strip_color ((char *) line, -1, STRIP_ALL) : NULL;
	char *tab = plain ? strchr (plain, '\t') : NULL;
	int shown = 0;

	if (tab)
	{
		*tab = 0;
		shown = nx_ui_react ((nx_key) sess, plain, tab + 1, summary ? summary : "");
	}
	g_free (plain);
	if (shown)
		ui_dirty ();
	return shown != 0;
}

void
fe_message (char *msg, int flags)
{
	nx_ui_message (msg, (flags & FE_MSG_ERROR) != 0);
	ui_dirty ();
}

void
fe_beep (session *sess)
{
	nx_ui_bell ();
}

void
fe_flash_window (struct session *sess)
{
	nx_ui_flash ();
}

/* ── the user list ─────────────────────────────────────────────────── */

/* The user list in the GUI's order (gui_ulist_sort, userlistgui.c):
   0 by rank then name (the default), 1 by name, 2/3 those reversed,
   anything else the core's own order. */
static gint
ulist_cmp (gconstpointer a, gconstpointer b, gpointer serv)
{
	const int s = prefs.hex_gui_ulist_sort;
	int r = (s == 0 || s == 2)
		? nick_cmp_az_ops (serv, (struct User *) a, (struct User *) b)
		: nick_cmp_alpha ((struct User *) a, (struct User *) b, serv);
	return s >= 2 ? -r : r;
}

static void
users_resync (session *sess)
{
	GList *list, *l;
	int pos = 0;

	nx_ui_users_clear ((nx_key) sess);
	list = g_list_reverse (userlist_double_list (sess));	/* it prepends */
	if (prefs.hex_gui_ulist_sort <= 3)
		list = g_list_sort_with_data (list, ulist_cmp, sess->server);
	for (l = list; l; l = l->next)
	{
		struct User *u = l->data;
		char *display = sess->server->metadata ? metadata_display (sess->server, u->nick) : NULL;

		nx_ui_user_set ((nx_key) sess, u->nick, u->prefix[0],
							 (u->away && prefs.hex_away_track ? NX_USER_AWAY : 0) | (u->bot ? NX_USER_BOT : 0), u->me, pos++,
							 display ? display : "");
		g_free (display);
	}
	g_list_free (list);
	if (g_getenv ("NX_TUI_TRACE"))
		g_printerr ("users_resync %s: %d users (total %d)\n", sess->channel, pos, sess->total);
	nx_ui_users_count ((nx_key) sess, sess->total, sess->ops);
	ui_dirty ();
}

/* The list is handed over whole, so not for every name: a channel of thousands
   arrives, or leaves in a netsplit, one name at a time. What changed waits a
   moment, longer when handing it over takes long. */
static GHashTable *users_changed;	/* session * */
static int users_tag;
static int users_wait = 20;		/* ms */

static gboolean
users_flush (gpointer unused)
{
	GHashTable *now = g_steal_pointer (&users_changed);
	GHashTableIter it;
	gpointer sess;
	const gint64 from = g_get_monotonic_time ();

	users_tag = 0;
	g_hash_table_iter_init (&it, now);
	while (g_hash_table_iter_next (&it, &sess, NULL))
		if (is_session (sess))
			users_resync (sess);
	g_hash_table_destroy (now);
	users_wait = CLAMP ((g_get_monotonic_time () - from) / 100, 20, 1000);	/* a tenth of the time */
	return G_SOURCE_REMOVE;
}

static void
users_later (session *sess)
{
	if (!users_changed)
		users_changed = g_hash_table_new (NULL, NULL);
	g_hash_table_add (users_changed, sess);
	if (!users_tag)
		users_tag = g_timeout_add_full (G_PRIORITY_HIGH, users_wait, users_flush, NULL, NULL);
}

void
fe_userlist_insert (struct session *sess, struct User *newuser, gboolean sel)
{
	users_later (sess);
}

int
fe_userlist_remove (struct session *sess, struct User *user)
{
	users_later (sess);
	return 0;
}

void
fe_userlist_rehash (struct session *sess, struct User *user)
{
	users_later (sess);
}

void
fe_userlist_update (session *sess, struct User *user)
{
	users_later (sess);
}

void
fe_userlist_numbers (struct session *sess)
{
	nx_ui_users_count ((nx_key) sess, sess->total, sess->ops);
	ui_dirty ();
}

void
fe_userlist_clear (struct session *sess)
{
	nx_ui_users_clear ((nx_key) sess);
	ui_dirty ();
}

void
fe_userlist_set_selected (struct session *sess)
{
}

void
fe_userlist_hide (session *sess)
{
}

void
fe_uselect (struct session *sess, char *word[], int do_clear, int scroll_to)
{
}

/* ── networks ──────────────────────────────────────────────────────── */

static void
net_state (server *serv)
{
	nx_ui_network_name ((nx_key) serv, server_get_network (serv, TRUE));
	nx_ui_network_nick ((nx_key) serv, serv->nick);
	nx_ui_network_state ((nx_key) serv, serv->connected, serv->connecting);
	nx_ui_network_away ((nx_key) serv, serv->is_away);
	if (serv->server_session)
		nx_ui_buffer_rename ((nx_key) serv->server_session, buf_name (serv->server_session));
	ui_dirty ();
}

void
fe_set_nick (struct server *serv, char *newnick)
{
	net_state (serv);
}

void
fe_change_nick (struct server *serv, char *nick, char *newnick)
{
	session *sess = find_dialog (serv, nick);
	if (sess)
		nx_ui_buffer_rename ((nx_key) sess, newnick);
	ui_dirty ();
}

void
fe_set_lag (server *serv, long lag)
{
	if (lag == -1)
	{
		if (!serv->lag_sent)
			return;
		lag = make_ping_time () - serv->lag_sent;
	}
	nx_ui_network_lag ((nx_key) serv, lag / 1000.0);
	ui_dirty ();
}

void
fe_set_throttle (server *serv)
{
	/* the queue got longer or shorter */
	GSList *l;
	for (l = sess_list; l; l = l->next)
		if (((session *) l->data)->server == serv)
			nx_ui_sending ((nx_key) l->data);
	ui_dirty ();
}

void
fe_sending (session *sess)
{
	nx_ui_sending ((nx_key) sess);
	ui_dirty ();
}

static session *sess_of (nx_key buf);

int
nx_core_sending (nx_key buf, int *queued)
{
	session *sess = sess_of (buf);
	const int waiting = sess ? sending_count (sess) : 0;
	*queued = sess ? sending_queued (sess) : 0;
	/* a line that came back has been sent, whatever the queue says */
	if (sess && sess->server->have_echo)
		*queued = MIN (*queued, waiting);
	return waiting;
}

const char *
nx_core_sending_text (nx_key buf, int i)
{
	session *sess = sess_of (buf);
	return sess ? sending_text (sess, i) : NULL;
}

void
nx_core_sending_stop (nx_key buf)
{
	session *sess = sess_of (buf);
	if (sess)
		sending_stop (sess);
	ui_dirty ();
}

void
fe_set_away (server *serv)
{
	net_state (serv);
}

void
fe_server_event (server *serv, int type, int arg)
{
	net_state (serv);
}

void
fe_progressbar_start (struct session *sess)
{
	if (sess->server)
		nx_ui_network_state ((nx_key) sess->server, sess->server->connected, 1);
	ui_dirty ();
}

void
fe_progressbar_end (struct server *serv)
{
	net_state (serv);
}

void
fe_bouncer_changed (server *serv)
{
	/* what the bouncer has for us changed: the window shows it */
	nx_ui_bouncer_changed ();
	net_state (serv);
}

/* ── prompts ───────────────────────────────────────────────────────── */

typedef struct
{
	void *cb;
	void *ud;
	int kind;	/* 0 str, 1 int, 2 bool */
} prompt_ctx;

static void
prompt_done (void *p, int ok, const char *text)
{
	prompt_ctx *c = p;
	switch (c->kind)
	{
	case 0:
		((void (*) (int, char *, void *)) c->cb) (!ok, (char *) text, c->ud);
		break;
	case 1:
		((void (*) (int, int, void *)) c->cb) (!ok, text ? atoi (text) : 0, c->ud);
		break;
	case 3:
		/* fe_get_file's contract: each file, then NULL once it's over */
		if (ok && text && *text)
			((void (*) (void *, char *)) c->cb) (c->ud, (char *) text);
		((void (*) (void *, char *)) c->cb) (c->ud, NULL);
		break;
	}
	g_free (c);
	ui_dirty ();
}

static void
bool_done (void *p, int yes)
{
	prompt_ctx *c = p;
	((void (*) (int, void *)) c->cb) (yes, c->ud);
	g_free (c);
	ui_dirty ();
}

void
fe_get_str (char *prompt, char *def, void *callback, void *ud)
{
	prompt_ctx *c = g_new0 (prompt_ctx, 1);
	c->cb = callback; c->ud = ud; c->kind = 0;
	nx_ui_prompt (prompt, def ? def : "", prompt_done, c);
	ui_dirty ();
}

void
fe_get_int (char *prompt, int def, void *callback, void *ud)
{
	char buf[32];
	prompt_ctx *c = g_new0 (prompt_ctx, 1);
	c->cb = callback; c->ud = ud; c->kind = 1;
	g_snprintf (buf, sizeof buf, "%d", def);
	nx_ui_prompt (prompt, buf, prompt_done, c);
	ui_dirty ();
}

void
fe_get_bool (char *title, char *prompt, void *callback, void *userdata)
{
	prompt_ctx *c = g_new0 (prompt_ctx, 1);
	c->cb = callback; c->ud = userdata; c->kind = 2;
	nx_ui_confirm (prompt, bool_done, c);
	ui_dirty ();
}

typedef struct
{
	void (*yes) (void *);
	void (*no) (void *);
	void *ud;
} confirm_ctx;

static void
confirm_done (void *p, int yes)
{
	confirm_ctx *c = p;
	if (yes && c->yes)
		c->yes (c->ud);
	else if (!yes && c->no)
		c->no (c->ud);
	g_free (c);
	ui_dirty ();
}

void
fe_confirm (const char *message, void (*yesproc)(void *), void (*noproc)(void *), void *ud)
{
	confirm_ctx *c = g_new0 (confirm_ctx, 1);
	c->yes = yesproc; c->no = noproc; c->ud = ud;
	nx_ui_confirm (message, confirm_done, c);
	ui_dirty ();
}

void
fe_get_file (const char *title, char *initial,
				 void (*callback) (void *userdata, char *file), void *userdata, int flags)
{
	/* a path prompt (the TUI has no file chooser) */
	prompt_ctx *p = g_new0 (prompt_ctx, 1);
	p->cb = (void *) callback; p->ud = userdata; p->kind = 3;
	nx_ui_prompt (title, initial ? initial : "", prompt_done, p);
	ui_dirty ();
}

/* ── the Channel List (/LIST) ───────────────────────────────────────── */

static GHashTable *chanlist_open;	/* server* → 1 while its list window is up */

int
fe_is_chanwindow (struct server *serv)
{
	return chanlist_open && g_hash_table_contains (chanlist_open, serv);
}

void
fe_add_chan_list (struct server *serv, char *chan, char *users, char *topic)
{
	nx_ui_chanlist_add ((nx_key) serv, chan, atoi (users), topic ? topic : "");
	ui_dirty ();
}

void
fe_chan_list_end (struct server *serv)
{
	nx_ui_chanlist_end ((nx_key) serv);
	ui_dirty ();
}

void
fe_open_chan_list (server *serv, char *filter, int do_refresh)
{
	if (!chanlist_open)
		chanlist_open = g_hash_table_new (NULL, NULL);
	g_hash_table_add (chanlist_open, serv);
	nx_ui_chanlist_begin ((nx_key) serv);
	if (do_refresh && serv->connected)
		serv->p_list_channels (serv, filter ? filter : "", 1);
	ui_dirty ();
}

/* the UI closed its Channel List: /LIST replies go back to the server tab */
void
nx_core_chanlist_closed (nx_key net)
{
	if (chanlist_open)
		g_hash_table_remove (chanlist_open, (void *) net);
}

void
nx_core_chanlist_refresh (nx_key net, const char *filter)
{
	server *serv = (server *) net;
	GSList *l;
	for (l = serv_list; l; l = l->next)
		if (l->data == serv && serv->connected)
		{
			fe_open_chan_list (serv, (char *) filter, TRUE);
			return;
		}
}

void
nx_core_join (nx_key net, const char *chan)
{
	server *serv = (server *) net;
	GSList *l;
	for (l = serv_list; l; l = l->next)
		if (l->data == serv && serv->connected)
		{
			serv->p_join (serv, (char *) chan, "");
			return;
		}
}

nx_key
nx_core_buffer_net (nx_key buf)
{
	session *sess = (session *) buf;
	return sess && is_session (sess) ? (nx_key) sess->server : 0;
}

int
nx_core_buffer_netlist_index (nx_key buf)
{
	session *sess = (session *) buf;
	if (!sess || !is_session (sess) || !sess->server->network)
		return -1;
	return g_slist_index (network_list, sess->server->network);
}

/* ── everything the TUI doesn't have (yet): see the design, §6 ─────── */

void
fe_add_rawlog (struct server *serv, char *text, int len, int outbound)
{
	char **lines = g_strsplit (text, "\r\n", 0), **p;
	for (p = lines; *p && **p; p++)
		nx_ui_rawlog ((nx_key) serv, *p, outbound);
	g_strfreev (lines);
}

/* ── File Transfers ─────────────────────────────────────────────────── */

void fe_dcc_add (struct DCC *dcc) { nx_ui_dcc_changed (); ui_dirty (); }
void fe_dcc_update (struct DCC *dcc) { nx_ui_dcc_changed (); ui_dirty (); }
void fe_dcc_remove (struct DCC *dcc) { nx_ui_dcc_changed (); ui_dirty (); }

int
nx_core_dcc_count (void)
{
	return g_slist_length (dcc_list);
}

void
nx_core_dcc_get (int i, nx_dcc *out)
{
	struct DCC *d = g_slist_nth_data (dcc_list, i);
	memset (out, 0, sizeof *out);
	if (!d)
		return;
	out->id = (nx_key) d;
	out->kind = d->type == TYPE_SEND ? 0 : d->type == TYPE_RECV ? 1 : 2;
	out->state = d->dccstat;
	out->nick = d->nick ? d->nick : "";
	out->file = d->file ? d->file : "";
	out->size = d->size;
	out->pos = d->type == TYPE_SEND ? d->ack : d->pos;
	out->cps = d->cps;
	out->eta = d->cps > 0 && d->size > out->pos ? (long) ((d->size - out->pos) / d->cps) : -1;
}

static struct DCC *
dcc_of (nx_key id)
{
	return g_slist_find (dcc_list, (void *) id) ? (struct DCC *) id : NULL;
}

void
nx_core_dcc_accept (nx_key id)
{
	struct DCC *d = dcc_of (id);
	if (d && d->type == TYPE_RECV && d->dccstat == STAT_QUEUED)
		dcc_get (d);
	else if (d && (d->type == TYPE_CHATRECV) && d->dccstat == STAT_QUEUED)
		dcc_get (d);
}

void
nx_core_dcc_abort (nx_key id)
{
	struct DCC *d = dcc_of (id);
	if (d)
		dcc_abort (d->serv ? d->serv->front_session : current_sess, d);
}

void
nx_core_dcc_resume (nx_key id)
{
	struct DCC *d = dcc_of (id);
	if (d && d->type == TYPE_RECV && d->dccstat == STAT_QUEUED)
		dcc_resume (d);
}

/* Clear: forget the finished ones (done, failed, aborted), as the GUI's */
void
nx_core_dcc_clear (void)
{
	GSList *l = dcc_list;
	while (l)
	{
		struct DCC *d = l->data;
		l = l->next;
		if (d->dccstat == STAT_DONE || d->dccstat == STAT_FAILED || d->dccstat == STAT_ABORTED)
			dcc_abort (d->serv ? d->serv->front_session : current_sess, d);
	}
}
void fe_notify_update (char *name) { nx_ui_lists_changed (); ui_dirty (); }
void fe_notify_ask (char *name, char *networks) {}
int fe_dcc_open_recv_win (int passive) { return nx_ui_open_transfers (passive); }
int fe_dcc_open_send_win (int passive) { return nx_ui_open_transfers (passive); }
int fe_dcc_open_chat_win (int passive) { return nx_ui_open_transfers (passive); }

/* /dcc send nick, without a file: which? */
typedef struct
{
	session *sess;
	char *nick;
	int maxcps, passive;
} send_ctx;

static void
send_file (void *p, char *file)
{
	send_ctx *c = p;

	if (file)
	{
		if (is_session (c->sess))	/* closed since? */
			dcc_send (c->sess, c->nick, file, c->maxcps, c->passive);
		return;
	}
	g_free (c->nick);
	g_free (c);
}

void
fe_dcc_send_filereq (struct session *sess, char *nick, int maxcps, int passive)
{
	send_ctx *c = g_new0 (send_ctx, 1);
	char *title = g_strdup_printf ("Send file to %s", nick);

	c->sess = sess; c->nick = g_strdup (nick); c->maxcps = maxcps; c->passive = passive;
	fe_get_file (title, NULL, send_file, c, FRF_MULTIPLE);
	g_free (title);
}

void fe_url_add (const char *text) { nx_ui_url_added (); ui_dirty (); }
void fe_pluginlist_update (void) { nx_ui_plugins_changed (); ui_dirty (); }
void fe_buttons_update (struct session *sess) {}
void fe_dlgbuttons_update (struct session *sess) {}
void fe_ignore_update (int level) { nx_ui_lists_changed (); ui_dirty (); }

/* /lastlog: sess's lines matching sstr (plain text, colours stripped;
   case-insensitive unless -m; a regex with -r) copied into lastlog_sess */
static int
lastlog_copy (session *sess, session *lastlog_sess, const char *sstr, search_flags flags, gboolean head)
{
	GRegex *re = NULL;
	char *nee = NULL;
	GPtrArray *hits;
	GArray *stamps;
	int i, n;

	if (flags & regexp)
	{
		GError *err = NULL;
		re = g_regex_new (sstr, (flags & case_match) ? 0 : G_REGEX_CASELESS, 0, &err);
		if (!re)
		{
			PrintText (lastlog_sess, err->message);
			g_error_free (err);
			return -1;
		}
	}
	else
		nee = (flags & case_match) ? g_strdup (sstr) : g_utf8_casefold (sstr, -1);

	/* first collect, then print: the source may be the lastlog window */
	hits = g_ptr_array_new_with_free_func (g_free);
	stamps = g_array_new (FALSE, FALSE, sizeof (time_t));
	n = nx_ui_line_count ((nx_key) sess);
	for (i = 0; i < n; i++)
	{
		time_t st = 0;
		const char *line = nx_ui_line_get ((nx_key) sess, i, &st);
		char *plain, *hay;
		gboolean hit;

		if (!line || !*line)
			continue;
		plain = strip_color (line, -1, STRIP_ALL);
		if (re)
			hit = g_regex_match (re, plain, 0, NULL);
		else
		{
			hay = (flags & case_match) ? g_strdup (plain) : g_utf8_casefold (plain, -1);
			hit = strstr (hay, nee) != NULL;
			g_free (hay);
		}
		g_free (plain);
		if (hit)
		{
			g_ptr_array_add (hits, g_strdup (line));
			g_array_append_val (stamps, st);
		}
	}
	if (head && hits->len)
	{
		char *h = g_strdup_printf ("\002%s\002 (%s): %u", sess->channel,
											server_get_network (sess->server, TRUE), hits->len);
		nx_ui_print ((nx_key) lastlog_sess, h, time (NULL), 0);
		g_free (h);
	}
	for (i = 0; i < (int) hits->len; i++)
		nx_ui_print ((nx_key) lastlog_sess, g_ptr_array_index (hits, i), g_array_index (stamps, time_t, i), 0);
	n = hits->len;
	g_ptr_array_free (hits, TRUE);
	g_array_free (stamps, TRUE);
	if (re)
		g_regex_unref (re);
	g_free (nee);
	ui_dirty ();
	return n;
}

void
fe_lastlog (session *sess, session *lastlog_sess, char *sstr, search_flags flags)
{
	if (!nx_ui_line_count ((nx_key) sess))
	{
		PrintText (lastlog_sess, _("Search buffer is empty.\n"));
		return;
	}
	/* one window on screen at a time: go to the results */
	fe_ctrl_gui (lastlog_sess, FE_GUI_FOCUS, 0);
	if (lastlog_copy (sess, lastlog_sess, sstr, flags, FALSE) == 0)
		PrintTextf (lastlog_sess, _("No matches for \"%s\".\n"), sstr);
}

int
fe_lastlog_append (session *sess, session *lastlog_sess, char *sstr, search_flags flags)
{
	return lastlog_copy (sess, lastlog_sess, sstr, flags, TRUE);
}

void fe_serverlist_open (session *sess) { nx_ui_open_network_list (); ui_dirty (); }
/* the input box, for scripts and /settext: the front buffer's line, any
   other's draft */
char *fe_get_inputbox_contents (struct session *sess) { return (char *) nx_ui_input_get ((nx_key) sess); }
int fe_get_inputbox_cursor (struct session *sess) { return nx_ui_input_cursor ((nx_key) sess); }
void fe_set_inputbox_contents (struct session *sess, char *text) { nx_ui_input_set ((nx_key) sess, text); ui_dirty (); }
void fe_set_inputbox_cursor (struct session *sess, int delta, int pos) { nx_ui_input_set_cursor ((nx_key) sess, delta, pos); ui_dirty (); }
void fe_menu_del (menu_entry *me) { nx_ui_menus_changed (); ui_dirty (); }
char *fe_menu_add (menu_entry *me) { nx_ui_menus_changed (); ui_dirty (); return NULL; }
void fe_menu_update (menu_entry *me) { nx_ui_menus_changed (); ui_dirty (); }
void fe_tray_set_flash (const char *filename1, const char *filename2, int timeout) {}
void fe_tray_set_file (const char *filename) {}
void fe_tray_set_icon (feicon icon) {}
void fe_tray_set_tooltip (const char *text) {}
const char *fe_get_default_font (void) { return NULL; }

void
fe_open_url (const char *url)
{
	nx_core_open_url (url);
}

/* ── the UI asking the core ────────────────────────────────────────── */

static session *
sess_of (nx_key buf)
{
	session *s = (session *) buf;
	return s && is_session (s) ? s : current_sess;
}

void
nx_core_input (nx_key buf, const char *text)
{
	session *sess = sess_of (buf);
	char *copy;
	if (!sess)
		return;
	copy = g_strdup (text);
	handle_multiline (sess, copy, TRUE, FALSE);
	g_free (copy);
	ui_dirty ();
}

void
nx_core_command (nx_key buf, const char *cmd)
{
	session *sess = sess_of (buf);
	char *copy;
	if (!sess)
		return;
	copy = g_strdup (cmd);
	if (*copy == '!')
		hexchat_exec (copy + 1);
	else
		handle_command (sess, copy, TRUE);
	g_free (copy);
	ui_dirty ();
}

void
nx_core_focus (nx_key buf)
{
	session *sess = sess_of (buf);
	if (sess)
		focus_sess (sess);
	ui_dirty ();
}

void
nx_core_window_focused (void)
{
	if (current_tab && is_session (current_tab))
		plugin_emit_dummy_print (current_tab, "Focus Window");
}

/* ── replies ── */

int
nx_core_history_older (nx_key buf, time_t oldest)
{
	session *sess = sess_of (buf);
	return sess && sess == (session *) buf && chathistory_older (sess, oldest) ? 1 : 0;
}

static char *
reply_plain (const char *line)
{
	return line ? strip_color ((char *) line, -1, STRIP_ALL) : NULL;
}

int
nx_core_reply_recent (nx_key buf, int i, const char **msgid, const char **line)
{
	static char *plain;
	session *sess = sess_of (buf);
	GList *l;

	if (!sess)
		return 0;
	l = reply_recent (sess, i + 1);
	if ((int) g_list_length (l) <= i)
	{
		g_list_free (l);
		return 0;
	}
	*msgid = g_list_nth_data (l, i);
	g_list_free (l);
	g_free (plain);
	plain = reply_plain (reply_lookup (sess, *msgid));
	*line = plain ? plain : "";
	return 1;
}

const char *
nx_core_reply_lookup (nx_key buf, const char *msgid)
{
	static char *plain;
	session *sess = sess_of (buf);

	g_free (plain);
	plain = sess ? reply_plain (reply_lookup (sess, msgid)) : NULL;
	return plain;
}

void
nx_core_reply_send (nx_key buf, const char *msgid, const char *text)
{
	session *sess = sess_of (buf);
	if (sess && msgid && *msgid)
	{
		/* several lines: the first is the answer, the rest follow it */
		char *copy = g_strdup (text + strspn (text, "\r\n")), *end = copy + strcspn (copy, "\r\n"), *rest = end;
		if (*end)
			rest = end + 1;
		*end = 0;
		reply_send (sess, msgid, copy);
		rest += strspn (rest, "\r\n");
		if (*rest)
			handle_multiline (sess, rest, TRUE, TRUE);
		g_free (copy);
	}
	ui_dirty ();
}

const char *
nx_core_user_meta (nx_key buf, const char *nick, const char *key)
{
	static char *out;
	session *sess = sess_of (buf);
	const char *v = sess && sess->server && nick && key ? metadata_get (sess->server, nick, key) : NULL;

	g_free (out);
	/* someone else's text: no codes in a menu */
	out = v ? strip_color (v, -1, STRIP_ALL) : g_strdup ("");
	return out;
}

void
nx_core_react (nx_key buf, const char *msgid, const char *emoji)
{
	session *sess = sess_of (buf);

	if (sess && sess->server && msgid && *msgid && emoji && *emoji)
		react_send (sess, msgid, emoji, !react_has (sess, msgid, emoji, sess->server->nick));
	ui_dirty ();
}

void
nx_core_users_resync (nx_key buf)
{
	session *sess = (session *) buf;
	if (sess && is_session (sess))
		users_resync (sess);
}

void
nx_core_close (nx_key buf)
{
	session *sess = sess_of (buf);
	if (!sess)
		return;
	if (sess_list && !sess_list->next)
	{
		hexchat_exit ();
		return;
	}
	fe_close_window (sess);
	ui_dirty ();
}

void
nx_core_quit (void)
{
	hexchat_exit ();
}

static int
complete_add (char **p, int *left, const char *s)
{
	const int n = strlen (s) + 1;
	if (n + 1 > *left)
		return 0;
	memcpy (*p, s, n);
	*p += n;
	*left -= n;
	return 1;
}

int
nx_core_complete (nx_key buf, const char *word, int at_start, char *out, int outlen)
{
	session *sess = sess_of (buf);
	char *p = out;
	int left = outlen, count = 0, i;
	const size_t wl = strlen (word);
	GSList *l;

	if (!sess || outlen < 2)
		return 0;
	out[0] = out[1] = 0;

	if (word[0] == prefs.hex_input_command_char[0])
	{
		/* commands: the core's, the user's, the plugins' */
		for (i = 0; xc_cmds[i].name; i++)
			if (!g_ascii_strncasecmp (xc_cmds[i].name, word + 1, wl - 1))
			{
				char tmp[128];
				g_snprintf (tmp, sizeof tmp, "%c%s", prefs.hex_input_command_char[0], xc_cmds[i].name);
				g_ascii_strdown (tmp, -1);
				count += complete_add (&p, &left, tmp);
			}
		for (l = command_list; l; l = l->next)
		{
			struct popup *pop = l->data;
			if (!g_ascii_strncasecmp (pop->name, word + 1, wl - 1))
			{
				char tmp[128];
				g_snprintf (tmp, sizeof tmp, "%c%s", prefs.hex_input_command_char[0], pop->name);
				count += complete_add (&p, &left, tmp);
			}
		}
	}
	else if (sess->server->chantypes && strchr (sess->server->chantypes, word[0]))
	{
		for (l = sess_list; l; l = l->next)
		{
			session *s = l->data;
			if (s->type == SESS_CHANNEL && s->channel[0] && !rfc_ncasecmp (s->channel, (char *) word, wl))
				count += complete_add (&p, &left, s->channel);
		}
	}
	else
	{
		/* people, best first: common/nickcomp.c */
		GPtrArray *c = userlist_complete (sess, word, NICKCOMP_LETTERS);
		guint k;
		for (k = 0; k < c->len; k++)
			count += complete_add (&p, &left, ((nickcomp_cand *) c->pdata[k])->nick);
		g_ptr_array_unref (c);
	}
	*p = 0;
	return count;
}

void
nx_core_nick_command (nx_key buf, const char *cmd, const char *nick)
{
	session *sess = sess_of (buf);
	char *buf2;
	char *host = _("Host unknown");
	char *account = _("Account unknown");
	struct User *user;
	int len;

	if (!sess)
		return;
	user = userlist_find (sess, nick);
	if (user)
	{
		if (user->hostname && strchr (user->hostname, '@'))
			host = strchr (user->hostname, '@') + 1;
		if (user->account)
			account = user->account;
	}
	len = strlen (cmd) + strlen (nick) * 2 + 512;
	buf2 = g_malloc (len);
	auto_insert (buf2, len, (unsigned char *) cmd, 0, 0, (char *) nick, sess->channel, "",
					 server_get_network (sess->server, TRUE), host,
					 sess->server->nick, (char *) nick, account);
	nx_core_command ((nx_key) sess, buf2);
	g_free (buf2);
}

int
nx_core_popup_count (void)
{
	return g_slist_length (popup_list);
}

void
nx_core_popup_get (int i, const char **name, const char **cmd)
{
	struct popup *pop = g_slist_nth_data (popup_list, i);
	*name = pop ? pop->name : "";
	*cmd = pop ? pop->cmd : "";
}

/* /MENU items for the main menu, as "Path/To/Label" */
int
nx_core_plugin_menu_get (int i, const char **path, const char **cmd, int *state, int *enabled)
{
	static char *full;
	GSList *l;
	int n = 0;

	for (l = menu_list; l; l = l->next)
	{
		menu_entry *me = l->data;
		if (!me->is_main)
			continue;
		if (n++ != i)
			continue;
		g_free (full);
		if (!me->label)
			full = g_strdup_printf ("%s/-", me->path + me->root_offset);	/* a separator */
		else if (me->path[me->root_offset])
			full = g_strdup_printf ("%s/%s", me->path + me->root_offset, me->label);
		else
			full = g_strdup (me->label);
		*path = full;
		*cmd = me->cmd ? me->cmd : "";
		*state = (me->ucmd || me->group) ? me->state : -1;
		*enabled = me->enable;
		return 1;
	}
	return 0;
}

void
nx_core_plugin_menu_run (nx_key buf, int i)
{
	session *sess = sess_of (buf);
	GSList *l;
	int n = 0;

	if (!sess)
		sess = current_sess;

	for (l = menu_list; l; l = l->next)
	{
		menu_entry *me = l->data;
		if (!me->is_main || n++ != i)
			continue;
		if (!sess)
			return;
		if (me->ucmd)
		{
			/* a toggle: flip it, run the matching command */
			me->state = !me->state;
			handle_command (sess, me->state ? me->cmd : me->ucmd, FALSE);
		}
		else if (me->group)
		{
			/* a radio: this one on, the rest of its group off */
			GSList *o;
			for (o = menu_list; o; o = o->next)
			{
				menu_entry *m = o->data;
				if (m->group && !g_strcmp0 (m->group, me->group) && !g_strcmp0 (m->path, me->path))
					m->state = 0;
			}
			me->state = 1;
			if (me->cmd)
				handle_command (sess, me->cmd, FALSE);
		}
		else if (me->cmd)
			handle_command (sess, me->cmd, FALSE);
		return;
	}
}

const char *
nx_core_ulist_doubleclick (void)
{
	return prefs.hex_gui_ulist_doubleclick;
}

int
nx_core_word_type (nx_key buf, const char *word)
{
	session *sess = sess_of (buf);
	int t = url_check_word (word);
	if (t)
		return t;
	if (sess && userlist_find (sess, word))
		return WORD_NICK;
	return 0;
}

void
nx_core_open_url (const char *url)
{
#ifdef __APPLE__
	const char *argv[] = { "open", url, NULL };
#elif defined (WIN32)
	const char *argv[] = { "explorer", url, NULL };
#else
	const char *argv[] = { "xdg-open", url, NULL };
#endif
	g_spawn_async (NULL, (char **) argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL
						| G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL);
}

/* A pref by its hexchat.conf name, through the core's own table. */
static const struct prefs *
pref_find (const char *name)
{
	int i;
	for (i = 0; vars[i].name; i++)
		if (!strcmp (vars[i].name, name))
			return &vars[i];
	return NULL;
}

int
nx_core_pref_int (const char *name)
{
	const struct prefs *p = pref_find (name);
	if (!p || p->type == TYPE_STR)
		return 0;
	return *((int *) &prefs + p->offset);	/* int prefs index in ints (STRUCT_OFFSET_INT) */
}

const char *
nx_core_pref_str (const char *name)
{
	const struct prefs *p = pref_find (name);
	if (!p || p->type != TYPE_STR)
		return "";
	return (char *) &prefs + p->offset;
}

void
nx_core_pref_set_str (const char *name, const char *value)
{
	const struct prefs *p = pref_find (name);
	if (!p || p->type != TYPE_STR)
		return;
	g_strlcpy ((char *) &prefs + p->offset, value, p->len);
	if (p->after_update)
		p->after_update ();
}

void
nx_core_pref_set_int (const char *name, int value)
{
	const struct prefs *p = pref_find (name);
	if (!p || p->type == TYPE_STR)
		return;
	*((int *) &prefs + p->offset) = p->type == TYPE_BOOL ? (value != 0) : value;
	if (p->after_update)
		p->after_update ();
}

void
nx_core_prefs_save (void)
{
	save_config ();
}

/* a fingerprint of every pref: changes when anything does (Preferences,
   /set, a script), so the UI can re-read what it draws from */
unsigned int
nx_core_prefs_version (void)
{
	const unsigned char *p = (const unsigned char *) &prefs;
	unsigned int h = 2166136261u;
	size_t i;
	for (i = 0; i < sizeof prefs; i++)
		h = (h ^ p[i]) * 16777619u;
	return h;
}

/* tui.conf: [tui] key=value, the TUI's own settings */
static GKeyFile *tui_conf;

static char *
tui_conf_path (void)
{
	return g_build_filename (get_xdir (), "tui.conf", NULL);
}

const char *
nx_core_tui_get (const char *key)
{
	static char *last;
	if (!tui_conf)
	{
		char *path = tui_conf_path ();
		tui_conf = g_key_file_new ();
		g_key_file_load_from_file (tui_conf, path, G_KEY_FILE_KEEP_COMMENTS, NULL);
		g_free (path);
	}
	g_free (last);
	last = g_key_file_get_string (tui_conf, "tui", key, NULL);
	return last ? last : "";
}

void
nx_core_tui_set (const char *key, const char *value)
{
	char *path;
	(void) nx_core_tui_get (key);	/* loads it */
	g_key_file_set_string (tui_conf, "tui", key, value);
	path = tui_conf_path ();
	g_key_file_save_to_file (tui_conf, path, NULL);
	g_free (path);
}
