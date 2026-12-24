/* tray-sni.c: the tray icon on Linux and the BSDs: a StatusNotifierItem (KDE,
 * GNOME with the AppIndicator extension, waybar, swaybar, xfce4-panel, ...),
 * its menu com.canonical.dbusmenu, both over GDBus. The panel asks for the menu
 * when it's about to show it, and gets it as it is then. */

#include "config.h"

#include <string.h>
#include <unistd.h>
#include <gio/gio.h>

#include "tray.h"

#define SNI_PATH "/StatusNotifierItem"
#define MENU_PATH "/MenuBar"
#define WATCHER "org.kde.StatusNotifierWatcher"

static const char sni_xml[] =
	"<node>"
	" <interface name='org.kde.StatusNotifierItem'>"
	"  <property name='Category' type='s' access='read'/>"
	"  <property name='Id' type='s' access='read'/>"
	"  <property name='Title' type='s' access='read'/>"
	"  <property name='Status' type='s' access='read'/>"
	"  <property name='IconName' type='s' access='read'/>"
	"  <property name='IconPixmap' type='a(iiay)' access='read'/>"
	"  <property name='AttentionIconName' type='s' access='read'/>"
	"  <property name='AttentionIconPixmap' type='a(iiay)' access='read'/>"
	"  <property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
	"  <property name='ItemIsMenu' type='b' access='read'/>"
	"  <property name='Menu' type='o' access='read'/>"
	"  <method name='ContextMenu'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
	"  <method name='Activate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
	"  <method name='ProvideXdgActivationToken'><arg type='s' direction='in'/></method>"
	"  <method name='SecondaryActivate'><arg type='i' direction='in'/><arg type='i' direction='in'/></method>"
	"  <method name='Scroll'><arg type='i' direction='in'/><arg type='s' direction='in'/></method>"
	"  <signal name='NewIcon'/>"
	"  <signal name='NewAttentionIcon'/>"
	"  <signal name='NewToolTip'/>"
	"  <signal name='NewStatus'><arg type='s'/></signal>"
	" </interface>"
	"</node>";

static const char menu_xml[] =
	"<node>"
	" <interface name='com.canonical.dbusmenu'>"
	"  <property name='Version' type='u' access='read'/>"
	"  <property name='TextDirection' type='s' access='read'/>"
	"  <property name='Status' type='s' access='read'/>"
	"  <method name='GetLayout'>"
	"   <arg type='i' name='parentId' direction='in'/>"
	"   <arg type='i' name='recursionDepth' direction='in'/>"
	"   <arg type='as' name='propertyNames' direction='in'/>"
	"   <arg type='u' name='revision' direction='out'/>"
	"   <arg type='(ia{sv}av)' name='layout' direction='out'/>"
	"  </method>"
	"  <method name='GetGroupProperties'>"
	"   <arg type='ai' name='ids' direction='in'/>"
	"   <arg type='as' name='propertyNames' direction='in'/>"
	"   <arg type='a(ia{sv})' name='properties' direction='out'/>"
	"  </method>"
	"  <method name='GetProperty'>"
	"   <arg type='i' name='id' direction='in'/>"
	"   <arg type='s' name='name' direction='in'/>"
	"   <arg type='v' name='value' direction='out'/>"
	"  </method>"
	"  <method name='Event'>"
	"   <arg type='i' name='id' direction='in'/>"
	"   <arg type='s' name='eventId' direction='in'/>"
	"   <arg type='v' name='data' direction='in'/>"
	"   <arg type='u' name='timestamp' direction='in'/>"
	"  </method>"
	"  <method name='EventGroup'>"
	"   <arg type='a(isvu)' name='events' direction='in'/>"
	"   <arg type='ai' name='idErrors' direction='out'/>"
	"  </method>"
	"  <method name='AboutToShow'>"
	"   <arg type='i' name='id' direction='in'/>"
	"   <arg type='b' name='needUpdate' direction='out'/>"
	"  </method>"
	"  <method name='AboutToShowGroup'>"
	"   <arg type='ai' name='ids' direction='in'/>"
	"   <arg type='ai' name='updatesNeeded' direction='out'/>"
	"   <arg type='ai' name='idErrors' direction='out'/>"
	"  </method>"
	"  <signal name='LayoutUpdated'><arg type='u'/><arg type='i'/></signal>"
	"  <signal name='ItemsPropertiesUpdated'>"
	"   <arg type='a(ia{sv})'/><arg type='a(ias)'/>"
	"  </signal>"
	" </interface>"
	"</node>";

static struct
{
	GDBusConnection *bus;
	GDBusNodeInfo *sni_info, *menu_info;
	guint sni_reg, menu_reg, name_id, watch_id;
	char *bus_name, *tooltip;
	int state;
	GArray *menu;				/* nx_tray_item, labels copied; dbusmenu's id is index + 1 */
	guint revision;
} tb;

/* ---- icon: ARGB32, network byte order, as the spec wants ---- */

static GVariant *
pixmap (gboolean any)
{
	GVariantBuilder b;

	g_variant_builder_init (&b, G_VARIANT_TYPE ("a(iiay)"));
	if (any)
	{
		int n, i;
		const guchar *p = nx_tray_pixels (tb.state, &n);
		guchar *argb = g_malloc ((gsize) n * n * 4);
		for (i = 0; i < n * n; i++)
		{
			argb[i * 4] = p[i * 4 + 3];
			memcpy (argb + i * 4 + 1, p + i * 4, 3);
		}
		g_variant_builder_add (&b, "(ii@ay)", n, n,
									  g_variant_new_from_data (G_VARIANT_TYPE ("ay"), argb, (gsize) n * n * 4, TRUE, g_free, argb));
	}
	return g_variant_builder_end (&b);
}

/* ---- the StatusNotifierItem ---- */

static GVariant *
sni_get (GDBusConnection *c, const char *sender, const char *path, const char *iface,
			const char *prop, GError **err, gpointer data)
{
	if (!strcmp (prop, "Category"))
		return g_variant_new_string ("Communications");
	if (!strcmp (prop, "Id") || !strcmp (prop, "Title"))
		return g_variant_new_string ("nexchat");
	if (!strcmp (prop, "Status"))
		return g_variant_new_string (tb.state == NX_TRAY_HILIGHT ? "NeedsAttention" : "Active");
	if (!strcmp (prop, "IconName") || !strcmp (prop, "AttentionIconName"))
		return g_variant_new_string ("");
	if (!strcmp (prop, "IconPixmap") || !strcmp (prop, "AttentionIconPixmap"))
		return pixmap (TRUE);
	if (!strcmp (prop, "ToolTip"))
		return g_variant_new ("(s@a(iiay)ss)", "", pixmap (FALSE), tb.tooltip ? tb.tooltip : "", "");
	if (!strcmp (prop, "ItemIsMenu"))
		return g_variant_new_boolean (FALSE);
	if (!strcmp (prop, "Menu"))
		return g_variant_new_object_path (MENU_PATH);
	return NULL;
}

static void
sni_call (GDBusConnection *c, const char *sender, const char *path, const char *iface,
			 const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
	if (!strcmp (method, "Activate"))
		nx_tray_clicked ();
	/* a panel on Wayland, just before Activate: what lets the window come up */
	else if (!strcmp (method, "ProvideXdgActivationToken") && g_variant_is_of_type (params, G_VARIANT_TYPE ("(s)")))
	{
		const char *t;

		g_variant_get (params, "(&s)", &t);
		nx_window_token (t);
	}
	g_dbus_method_invocation_return_value (inv, NULL);
}

static const GDBusInterfaceVTable sni_vtable = { sni_call, sni_get, NULL, { 0 } };

static void
sni_emit (const char *signal, GVariant *args)
{
	g_dbus_connection_emit_signal (tb.bus, NULL, SNI_PATH, "org.kde.StatusNotifierItem", signal, args, NULL);
}

/* ---- the menu as com.canonical.dbusmenu ---- */

static void
clear_item (gpointer p)
{
	g_free ((char *) ((nx_tray_item *) p)->label);
}

static void
menu_rebuild (void)
{
	int i, n;
	const nx_tray_item *items = nx_tray_items (&n);

	g_array_set_size (tb.menu, 0);
	for (i = 0; i < n; i++)
	{
		nx_tray_item it = items[i];
		it.label = g_strdup (it.label);
		g_array_append_val (tb.menu, it);
	}
	tb.revision++;
}

#define ITEM(i) g_array_index (tb.menu, nx_tray_item, i)

static GVariant *
item_props (guint i)
{
	GVariantBuilder p;
	nx_tray_item *it = &ITEM (i);

	g_variant_builder_init (&p, G_VARIANT_TYPE ("a{sv}"));
	if (!it->label)
	{
		g_variant_builder_add (&p, "{sv}", "type", g_variant_new_string ("separator"));
		return g_variant_builder_end (&p);
	}
	/* "_" is a mnemonic there: a channel's own is doubled */
	char **parts = g_strsplit (it->label, "_", -1), *label = g_strjoinv ("__", parts);
	g_variant_builder_add (&p, "{sv}", "label", g_variant_new_string (label));
	g_strfreev (parts);
	g_free (label);
	if (it->off)
		g_variant_builder_add (&p, "{sv}", "enabled", g_variant_new_boolean (FALSE));
	if (it->on >= 0)
	{
		g_variant_builder_add (&p, "{sv}", "toggle-type", g_variant_new_string ("checkmark"));
		g_variant_builder_add (&p, "{sv}", "toggle-state", g_variant_new_int32 (it->on));
	}
	if (i + 1 < tb.menu->len && ITEM (i + 1).depth > it->depth)
		g_variant_builder_add (&p, "{sv}", "children-display", g_variant_new_string ("submenu"));
	return g_variant_builder_end (&p);
}

/* the items from *i on that are this deep */
static GVariant *
layout (guint *i, int depth, int id, GVariant *props)
{
	GVariantBuilder kids;

	g_variant_builder_init (&kids, G_VARIANT_TYPE ("av"));
	while (*i < tb.menu->len && ITEM (*i).depth >= depth)
	{
		guint at = (*i)++;
		g_variant_builder_add (&kids, "v", layout (i, depth + 1, at + 1, item_props (at)));
	}
	return g_variant_new ("(i@a{sv}av)", id, props, &kids);
}

static GVariant *
root_props (void)
{
	GVariantBuilder p;

	g_variant_builder_init (&p, G_VARIANT_TYPE ("a{sv}"));
	g_variant_builder_add (&p, "{sv}", "children-display", g_variant_new_string ("submenu"));
	return g_variant_builder_end (&p);
}

static void
menu_call (GDBusConnection *c, const char *sender, const char *path, const char *iface,
			  const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
	if (!strcmp (method, "GetLayout"))
	{
		GVariant *l;

		if (!tb.menu->len)
			menu_rebuild ();
		/* the whole tree every time; the menu is small */
		guint i = 0;
		l = layout (&i, 0, 0, root_props ());
		g_dbus_method_invocation_return_value (inv, g_variant_new ("(u@(ia{sv}av))", tb.revision, l));
	}
	else if (!strcmp (method, "AboutToShow"))
	{
		gint32 id;

		g_variant_get (params, "(i)", &id);
		if (id == 0)
		{
			menu_rebuild ();
			g_dbus_method_invocation_return_value (inv, g_variant_new ("(b)", TRUE));
		}
		else
			g_dbus_method_invocation_return_value (inv, g_variant_new ("(b)", FALSE));
	}
	else if (!strcmp (method, "AboutToShowGroup"))
	{
		menu_rebuild ();
		g_dbus_method_invocation_return_value (inv, g_variant_new ("(@ai@ai)",
							g_variant_new_array (G_VARIANT_TYPE_INT32, NULL, 0),
							g_variant_new_array (G_VARIANT_TYPE_INT32, NULL, 0)));
	}
	else if (!strcmp (method, "Event") || !strcmp (method, "EventGroup"))
	{
		gint32 id;
		const char *ev;

		if (!strcmp (method, "Event"))
		{
			g_variant_get (params, "(i&svu)", &id, &ev, NULL, NULL);
			g_dbus_method_invocation_return_value (inv, NULL);
		}
		else
		{
			GVariantIter *it;

			g_variant_get (params, "(a(isvu))", &it);
			if (!g_variant_iter_next (it, "(i&svu)", &id, &ev, NULL, NULL))
				id = -1, ev = "";
			g_variant_iter_free (it);
			g_dbus_method_invocation_return_value (inv, g_variant_new ("(@ai)",
								g_variant_new_array (G_VARIANT_TYPE_INT32, NULL, 0)));
		}
		if (!strcmp (ev, "clicked") && id > 0 && (guint) id <= tb.menu->len && !ITEM (id - 1).off)
			nx_tray_picked (ITEM (id - 1).id);
	}
	else if (!strcmp (method, "GetGroupProperties"))
	{
		GVariantBuilder b;
		GVariantIter *ids;
		gint32 id;

		g_variant_get (params, "(aias)", &ids, NULL);
		g_variant_builder_init (&b, G_VARIANT_TYPE ("a(ia{sv})"));
		while (g_variant_iter_next (ids, "i", &id))
			if (id > 0 && (guint) id <= tb.menu->len)
				g_variant_builder_add (&b, "(i@a{sv})", id, item_props (id - 1));
		g_variant_iter_free (ids);
		g_dbus_method_invocation_return_value (inv, g_variant_new ("(@a(ia{sv}))", g_variant_builder_end (&b)));
	}
	else if (!strcmp (method, "GetProperty"))
		g_dbus_method_invocation_return_error (inv, G_DBUS_ERROR, G_DBUS_ERROR_INVALID_ARGS,
															"use GetGroupProperties");
	else
		g_dbus_method_invocation_return_error (inv, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD, "%s", method);
}

static GVariant *
menu_get (GDBusConnection *c, const char *sender, const char *path, const char *iface,
			 const char *prop, GError **err, gpointer data)
{
	if (!strcmp (prop, "Version"))
		return g_variant_new_uint32 (3);
	if (!strcmp (prop, "TextDirection"))
		return g_variant_new_string ("ltr");
	if (!strcmp (prop, "Status"))
		return g_variant_new_string ("normal");
	return NULL;
}

static const GDBusInterfaceVTable menu_vtable = { menu_call, menu_get, NULL, { 0 } };

/* ---- registering with the panel ---- */

static void
watcher_appeared (GDBusConnection *c, const char *name, const char *owner, gpointer data)
{
	g_dbus_connection_call (c, WATCHER, "/StatusNotifierWatcher", WATCHER,
									"RegisterStatusNotifierItem",
									/* in a Flatpak that name can't be had: the path, and it's from us */
									g_variant_new ("(s)", g_file_test ("/.flatpak-info", G_FILE_TEST_EXISTS) ? SNI_PATH : tb.bus_name),
									NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

int
nx_tray_new (void)
{
	static int count;

	if (tb.bus)
		return 1;
	if (!(tb.bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL)))
		return 0;
	g_dbus_connection_set_exit_on_close (tb.bus, FALSE);
	tb.menu = g_array_new (FALSE, FALSE, sizeof (nx_tray_item));
	g_array_set_clear_func (tb.menu, clear_item);
	tb.sni_info = g_dbus_node_info_new_for_xml (sni_xml, NULL);
	tb.menu_info = g_dbus_node_info_new_for_xml (menu_xml, NULL);
	tb.sni_reg = g_dbus_connection_register_object (tb.bus, SNI_PATH, tb.sni_info->interfaces[0], &sni_vtable, NULL, NULL, NULL);
	tb.menu_reg = g_dbus_connection_register_object (tb.bus, MENU_PATH, tb.menu_info->interfaces[0], &menu_vtable, NULL, NULL, NULL);
	/* the name the spec asks for; the panel is told it, now or when it comes */
	tb.bus_name = g_strdup_printf ("org.kde.StatusNotifierItem-%d-%d", (int) getpid (), ++count);
	tb.name_id = g_bus_own_name_on_connection (tb.bus, tb.bus_name, G_BUS_NAME_OWNER_FLAGS_NONE, NULL, NULL, NULL, NULL);
	tb.watch_id = g_bus_watch_name_on_connection (tb.bus, WATCHER, G_BUS_NAME_WATCHER_FLAGS_NONE, watcher_appeared, NULL, NULL, NULL);
	return 1;
}

void
nx_tray_free (void)
{
	if (!tb.bus)
		return;
	g_bus_unwatch_name (tb.watch_id);
	g_bus_unown_name (tb.name_id);
	g_dbus_connection_unregister_object (tb.bus, tb.sni_reg);
	g_dbus_connection_unregister_object (tb.bus, tb.menu_reg);
	g_dbus_node_info_unref (tb.sni_info);
	g_dbus_node_info_unref (tb.menu_info);
	g_array_unref (tb.menu);
	g_free (tb.bus_name);
	g_free (tb.tooltip);
	g_object_unref (tb.bus);
	memset (&tb, 0, sizeof tb);
}

void
nx_tray_set (int state, int count, const char *tooltip)
{
	if (!tb.bus)
		return;
	if (state != tb.state)
	{
		tb.state = state;
		sni_emit ("NewIcon", NULL);
		sni_emit ("NewAttentionIcon", NULL);
		sni_emit ("NewStatus", g_variant_new ("(s)", state == NX_TRAY_HILIGHT ? "NeedsAttention" : "Active"));
	}
	if (g_strcmp0 (tooltip, tb.tooltip))
	{
		g_free (tb.tooltip);
		tb.tooltip = g_strdup (tooltip);
		sni_emit ("NewToolTip", NULL);
	}
}

/* Wayland has no way to hide a window, and only the desktop raises one */
int nx_window_can_hide (void) { return 0; }
int nx_window_hidden (void) { return 0; }
void nx_window_show (int show) {}

static char *window_token;

void
nx_window_token (const char *token)
{
	g_free (window_token);
	window_token = g_strdup (token);
}

const char *
nx_window_token_take (void)
{
	static char *taken;

	g_free (taken);
	taken = window_token;
	window_token = NULL;
	return taken ? taken : "";
}
