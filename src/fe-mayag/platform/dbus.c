/* dbus.c: the Linux desktop, asked over D-Bus: notifications, the file
   chooser (the portal's, the only one a Flatpak has) and dark mode. GIO is
   all it takes, so there's no notify-send or GTK to be missing at run time. */

#include "config.h"

#include <string.h>
#include <glib.h>
#include <gio/gio.h>

#include "bridge.h"
#include "dbus.h"
#include "tray.h"

#define PORTAL "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define NOTIFY "org.freedesktop.Notifications"
#define NOTIFY_PATH "/org/freedesktop/Notifications"
#define APP_ID "io.github.nexchat"		/* data/misc/io.github.nexchat.desktop */

static GDBusConnection *
session (void)
{
	static GDBusConnection *bus;
	static gboolean tried;

	if (!tried)
	{
		tried = TRUE;
		bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
	}
	return bus;
}

/* a number the portal wrapped once or twice; takes v */
static guint32
unwrap_u32 (GVariant *v)
{
	guint32 n = 0;

	while (g_variant_is_of_type (v, G_VARIANT_TYPE_VARIANT))
	{
		GVariant *in = g_variant_get_variant (v);
		g_variant_unref (v);
		v = in;
	}
	if (g_variant_is_of_type (v, G_VARIANT_TYPE_UINT32))
		n = g_variant_get_uint32 (v);
	g_variant_unref (v);
	return n;
}

/* ── dark mode ─────────────────────────────────────────────────────── */

static int dark_now = -1;		/* -1: not known yet */

static void
setting_changed (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
					  const char *signal, GVariant *params, gpointer ud)
{
	const char *ns, *key;
	GVariant *v = NULL;

	if (!g_variant_is_of_type (params, G_VARIANT_TYPE ("(ssv)")))
		return;
	g_variant_get (params, "(&s&sv)", &ns, &key, &v);
	if (!strcmp (ns, "org.freedesktop.appearance") && !strcmp (key, "color-scheme"))
		dark_now = unwrap_u32 (v) == 1;
	else
		g_variant_unref (v);
}

int
nx_dbus_dark (void)
{
	static gboolean listening;
	GDBusConnection *bus = session ();
	GVariant *r, *v = NULL;

	if (dark_now >= 0 || !bus)
		return dark_now > 0;
	/* told when it changes: asked until there's an answer, and not at every
	   focus after that (a call that waits, on the thread that draws) */
	if (!listening)
	{
		listening = TRUE;
		g_dbus_connection_signal_subscribe (bus, PORTAL, "org.freedesktop.portal.Settings", "SettingChanged",
														PORTAL_PATH, "org.freedesktop.appearance", G_DBUS_SIGNAL_FLAGS_NONE,
														setting_changed, NULL, NULL);
	}
	r = g_dbus_connection_call_sync (bus, PORTAL, PORTAL_PATH, "org.freedesktop.portal.Settings", "Read",
												g_variant_new ("(ss)", "org.freedesktop.appearance", "color-scheme"),
												G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
	if (!r)
		return 0;
	g_variant_get (r, "(v)", &v);
	dark_now = unwrap_u32 (v) == 1;
	g_variant_unref (r);
	return dark_now;
}

/* ── notifications ─────────────────────────────────────────────────── */

static GHashTable *shown;		/* the service's id -> the tab it's about ("": none) */
static int markup = -1;			/* the service reads a body as markup: ours is escaped */

static void
notify_signal (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
					const char *signal, GVariant *params, gpointer ud)
{
	guint32 id = 0;

	/* every program's are told to every program: only ours are in the table */
	if (!strcmp (signal, "ActivationToken") && g_variant_is_of_type (params, G_VARIANT_TYPE ("(us)")))
	{
		/* comes just before the click it belongs to: what lets the window come to the front */
		const char *token;

		g_variant_get (params, "(u&s)", &id, &token);
		if (g_hash_table_contains (shown, GUINT_TO_POINTER (id)))
			nx_window_token (token);
	}
	else if (!strcmp (signal, "ActionInvoked") && g_variant_is_of_type (params, G_VARIANT_TYPE ("(us)")))
	{
		const char *action;
		char *tab;

		g_variant_get (params, "(u&s)", &id, &action);
		tab = g_strdup (g_hash_table_lookup (shown, GUINT_TO_POINTER (id)));
		if (tab && *tab && !strcmp (action, "default"))
			nx_core_notification_picked (tab, NULL);
		g_free (tab);
	}
	else if (!strcmp (signal, "NotificationClosed") && g_variant_is_of_type (params, G_VARIANT_TYPE ("(uu)")))
	{
		g_variant_get (params, "(uu)", &id, NULL);
		g_hash_table_remove (shown, GUINT_TO_POINTER (id));
	}
}

static void
notified (GObject *bus, GAsyncResult *res, gpointer tab)
{
	GVariant *r = g_dbus_connection_call_finish (G_DBUS_CONNECTION (bus), res, NULL);
	guint32 id = 0;

	if (r)
	{
		g_variant_get (r, "(u)", &id);
		g_variant_unref (r);
	}
	if (id)
		g_hash_table_insert (shown, GUINT_TO_POINTER (id), tab);
	else
		g_free (tab);
}

int
nx_dbus_notify (const char *title, const char *body, const char *tab)
{
	GDBusConnection *bus = session ();
	GVariantBuilder actions, hints;
	char *text;

	if (!bus)
		return 0;
	if (markup < 0)
	{
		/* is anything there to show it? and how does it read a body? */
		GVariant *r = g_dbus_connection_call_sync (bus, NOTIFY, NOTIFY_PATH, NOTIFY, "GetCapabilities", NULL,
																 G_VARIANT_TYPE ("(as)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
		const char **caps;

		if (!r)
			return 0;
		g_variant_get (r, "(^a&s)", &caps);
		markup = g_strv_contains (caps, "body-markup");
		g_free (caps);
		g_variant_unref (r);
		shown = g_hash_table_new_full (NULL, NULL, NULL, g_free);
		g_dbus_connection_signal_subscribe (bus, NOTIFY, NOTIFY, NULL, NOTIFY_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
														notify_signal, NULL, NULL);
	}

	g_variant_builder_init (&actions, G_VARIANT_TYPE ("as"));
	if (tab && *tab)
	{
		/* a click on it goes to what it's about */
		g_variant_builder_add (&actions, "s", "default");
		g_variant_builder_add (&actions, "s", "Show");
	}
	g_variant_builder_init (&hints, G_VARIANT_TYPE ("a{sv}"));
	/* whose it is: the icon and name beside it, and its place in the list */
	g_variant_builder_add (&hints, "{sv}", "desktop-entry", g_variant_new_string (APP_ID));
	g_variant_builder_add (&hints, "{sv}", "category", g_variant_new_string ("im.received"));
	/* the text is from the network: never markup of its own */
	text = markup ? g_markup_escape_text (body ? body : "", -1) : g_strdup (body ? body : "");
	g_dbus_connection_call (bus, NOTIFY, NOTIFY_PATH, NOTIFY, "Notify",
									g_variant_new ("(susssasa{sv}i)", "nexchat", (guint32) 0, APP_ID, title ? title : "", text,
														&actions, &hints, (gint32) -1),
									G_VARIANT_TYPE ("(u)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, notified, g_strdup (tab ? tab : ""));
	g_free (text);
	return 1;
}

void
nx_dbus_unnotify (const char *tab)
{
	GHashTableIter it;
	gpointer id, about;

	if (!shown || !tab || !*tab)
		return;
	g_hash_table_iter_init (&it, shown);
	while (g_hash_table_iter_next (&it, &id, &about))
	{
		if (strcmp (about, tab))
			continue;
		g_dbus_connection_call (session (), NOTIFY, NOTIFY_PATH, NOTIFY, "CloseNotification",
										g_variant_new ("(u)", GPOINTER_TO_UINT (id)), NULL, G_DBUS_CALL_FLAGS_NONE, -1,
										NULL, NULL, NULL);
		g_hash_table_iter_remove (&it);
	}
}

/* ── the file chooser ──────────────────────────────────────────────── */

typedef struct
{
	nx_files_done done;
	void *ud;
	guint sub;
} choosing;

static void
choose_end (GDBusConnection *bus, choosing *c)
{
	g_dbus_connection_signal_unsubscribe (bus, c->sub);
	c->done (c->ud, NULL);
	g_free (c);
}

/* the portal's Response: 0 and the files' URIs, or it was closed */
static void
chosen (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
		  const char *signal, GVariant *params, gpointer ud)
{
	choosing *c = ud;
	guint32 response = 2;
	GVariant *results = NULL, *uris = NULL;

	if (g_variant_is_of_type (params, G_VARIANT_TYPE ("(ua{sv})")))
		g_variant_get (params, "(u@a{sv})", &response, &results);
	if (response == 0 && results)
		uris = g_variant_lookup_value (results, "uris", G_VARIANT_TYPE_STRING_ARRAY);
	if (uris)
	{
		gsize i, n;
		const char **all = g_variant_get_strv (uris, &n);

		for (i = 0; i < n; i++)
		{
			char *file = g_filename_from_uri (all[i], NULL, NULL);

			if (file)
				c->done (c->ud, file);
			g_free (file);
		}
		g_free (all);
		g_variant_unref (uris);
	}
	if (results)
		g_variant_unref (results);
	choose_end (bus, c);
}

static void
choose_asked (GObject *bus, GAsyncResult *res, gpointer ud)
{
	GVariant *r = g_dbus_connection_call_finish (G_DBUS_CONNECTION (bus), res, NULL);

	if (r)
		g_variant_unref (r);		/* the answer comes later, as its Response */
	else
		choose_end (G_DBUS_CONNECTION (bus), ud);
}

int
nx_dbus_choose_file (const char *title, const char *initial, int flags, nx_files_done done, void *ud)
{
	static int version = -1;		/* of the portal's chooser; 0: there's none */
	GDBusConnection *bus = session ();
	GVariantBuilder o;
	choosing *c;
	char *token, *sender, *path, *name;

	if (!bus)
		return 0;
	if (version < 0)
	{
		GVariant *v = NULL, *r = g_dbus_connection_call_sync (bus, PORTAL, PORTAL_PATH, "org.freedesktop.DBus.Properties", "Get",
			g_variant_new ("(ss)", "org.freedesktop.portal.FileChooser", "version"),
			G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);

		version = 0;
		if (r)
		{
			g_variant_get (r, "(v)", &v);
			version = (int) unwrap_u32 (v);
			g_variant_unref (r);
		}
	}
	/* folders came with its third version */
	if (version < 1 || ((flags & NX_FILE_FOLDER) && version < 3))
		return 0;

	/* the request's path is known before it's made, so its answer can't be missed */
	token = g_strdup_printf ("nexchat%u", g_random_int ());
	sender = g_strdup (g_dbus_connection_get_unique_name (bus) + 1);
	g_strdelimit (sender, ".", '_');
	path = g_strdup_printf (PORTAL_PATH "/request/%s/%s", sender, token);
	c = g_new0 (choosing, 1);
	c->done = done;
	c->ud = ud;
	c->sub = g_dbus_connection_signal_subscribe (bus, PORTAL, "org.freedesktop.portal.Request", "Response", path, NULL,
																G_DBUS_SIGNAL_FLAGS_NONE, chosen, c, NULL);

	g_variant_builder_init (&o, G_VARIANT_TYPE ("a{sv}"));
	g_variant_builder_add (&o, "{sv}", "handle_token", g_variant_new_string (token));
	if (flags & NX_FILE_MULTI)
		g_variant_builder_add (&o, "{sv}", "multiple", g_variant_new_boolean (TRUE));
	if (flags & NX_FILE_FOLDER)
		g_variant_builder_add (&o, "{sv}", "directory", g_variant_new_boolean (TRUE));
	if (initial && strchr (initial, '/'))
	{
		/* where it starts: the folder itself, or the one the file is in */
		char *dir = flags & NX_FILE_FOLDER ? g_strdup (initial) : g_path_get_dirname (initial);

		if (g_file_test (dir, G_FILE_TEST_IS_DIR))
			g_variant_builder_add (&o, "{sv}", "current_folder", g_variant_new_bytestring (dir));
		g_free (dir);
	}
	if ((flags & NX_FILE_SAVE) && initial && *initial)
	{
		name = g_path_get_basename (initial);
		g_variant_builder_add (&o, "{sv}", "current_name", g_variant_new_string (name));
		g_free (name);
	}
	/* a window's title, not the question a typed path is asked with */
	name = g_strdup (title ? title : "");
	if (g_str_has_suffix (name, ":"))
		name[strlen (name) - 1] = 0;
	g_dbus_connection_call (bus, PORTAL, PORTAL_PATH, "org.freedesktop.portal.FileChooser",
									flags & NX_FILE_SAVE ? "SaveFile" : "OpenFile",
									g_variant_new ("(ssa{sv})", "", name, &o),
									G_VARIANT_TYPE ("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, choose_asked, c);
	g_free (name);
	g_free (path);
	g_free (sender);
	g_free (token);
	return 1;
}
