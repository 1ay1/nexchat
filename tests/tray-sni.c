/* The Linux tray icon (src/fe-mayag/platform/tray-sni.c) against a panel played
 * here, on a session bus of its own: it registers, has an icon and a tooltip,
 * hands over its menu, and a click in that comes back. Exit 77 without a
 * dbus-daemon. */

#include <string.h>
#include <gio/gio.h>

#include "tray.h"

static int picked, clicked, fails;
static char *item;
static unsigned char px[4 * 4 * 4];

const nx_tray_item *
nx_tray_items (int *n)
{
	static const nx_tray_item items[] = {
		{ "Show Window", 1, 0, -1, 0 }, { NULL, 0, 0, -1, 0 }, { "Change Status", 0, 0, -1, 0 },
		{ "Away", 2, 1, 1, 0 }, { "Back", 3, 1, 0, 0 }, { "#a_b", 100, 0, -1, 0 }, { "Greyed", 9, 0, -1, 1 },
	};
	*n = G_N_ELEMENTS (items);
	return items;
}
void nx_tray_picked (int id) { picked = id; }
void nx_tray_clicked (void) { clicked++; }
const unsigned char *nx_tray_pixels (int state, int *size)
{
	memset (px, state == NX_TRAY_HILIGHT ? 200 : 100, sizeof px);
	*size = 4;
	return px;
}

static void
check (gboolean ok, const char *what)
{
	g_print ("%s %s\n", ok ? "ok:  " : "FAIL:", what);
	fails += !ok;
}

static void
watcher_call (GDBusConnection *c, const char *sender, const char *path, const char *iface,
				  const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
	g_variant_get (params, "(s)", &item);
	g_dbus_method_invocation_return_value (inv, NULL);
}

static void
got (GObject *src, GAsyncResult *res, gpointer out)
{
	GError *e = NULL;
	GVariant *r = g_dbus_connection_call_finish (G_DBUS_CONNECTION (src), res, &e);
	if (e)
		g_print ("%s\n", e->message);
	*(GVariant **) out = r ? r : g_variant_ref_sink (g_variant_new ("()"));
}

static char *
ask (GDBusConnection *panel, const char *path, const char *iface, const char *method, GVariant *args)
{
	GVariant *r = NULL;
	char *s;
	g_dbus_connection_call (panel, item, path, iface, method, args, NULL, G_DBUS_CALL_FLAGS_NONE, 5000, NULL, got, &r);
	while (!r)
		g_main_context_iteration (NULL, TRUE);
	s = g_variant_print (r, FALSE);
	g_variant_unref (r);
	return s;
}
#define PROPS "org.freedesktop.DBus.Properties"
#define SNI "org.kde.StatusNotifierItem"
#define MENU "com.canonical.dbusmenu"

int
main (void)
{
	static const GDBusInterfaceVTable vt = { watcher_call, NULL, NULL, { 0 } };
	char *daemon = g_find_program_in_path ("dbus-daemon"), *s;
	GTestDBus *bus;
	GDBusConnection *panel;
	GDBusNodeInfo *info;
	gint64 end;

	if (!daemon)
		return 77;
	bus = g_test_dbus_new (G_TEST_DBUS_NONE);
	g_test_dbus_up (bus);
	panel = g_dbus_connection_new_for_address_sync (g_test_dbus_get_bus_address (bus),
		G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION, NULL, NULL, NULL);
	info = g_dbus_node_info_new_for_xml ("<node><interface name='org.kde.StatusNotifierWatcher'>"
		"<method name='RegisterStatusNotifierItem'><arg type='s' direction='in'/></method></interface></node>", NULL);
	g_dbus_connection_register_object (panel, "/StatusNotifierWatcher", info->interfaces[0], &vt, NULL, NULL, NULL);

	/* nexchat first, the panel after: as when the panel restarts */
	check (nx_tray_new (), "there's a session bus to be on");
	g_bus_own_name_on_connection (panel, "org.kde.StatusNotifierWatcher", 0, NULL, NULL, NULL, NULL);
	end = g_get_monotonic_time () + 5 * G_USEC_PER_SEC;
	while (!item && g_get_monotonic_time () < end)
		if (!g_main_context_iteration (NULL, FALSE))
			g_usleep (1000);
	check (item != NULL, "it registers with a panel that comes later");
	if (!item)
		return 1;

	nx_tray_set (NX_TRAY_HILIGHT, 2, "2 new messages");
	s = ask (panel, "/StatusNotifierItem", PROPS, "GetAll", g_variant_new ("(s)", SNI));
	check (strstr (s, "'NeedsAttention'") && strstr (s, "2 new messages") && strstr (s, "(4, 4, [byte 0xc8"), "a mention asks for attention, with its icon and what's new");
	s = ask (panel, "/MenuBar", MENU, "AboutToShow", g_variant_new ("(i)", 0));
	s = ask (panel, "/MenuBar", MENU, "GetLayout", g_variant_new ("(iias)", 0, -1, NULL));
	check (strstr (s, "'Show Window'") && strstr (s, "'separator'") && strstr (s, "'submenu'"), "the menu is handed over");
	check (strstr (s, "'#a__b'") != NULL, "a _ in a channel's name isn't a mnemonic");
	check (strstr (s, "'toggle-state': <1>") && strstr (s, "'enabled': <false>"), "with its ticks and greyed items");
	ask (panel, "/MenuBar", MENU, "Event", g_variant_new ("(isvu)", 6, "clicked", g_variant_new_int32 (0), 0));
	check (picked == 100, "a click on an item comes back as that item");
	picked = 0;
	ask (panel, "/MenuBar", MENU, "Event", g_variant_new ("(isvu)", 7, "clicked", g_variant_new_int32 (0), 0));
	check (picked == 0, "a greyed one does nothing");
	ask (panel, "/StatusNotifierItem", SNI, "Activate", g_variant_new ("(ii)", 0, 0));
	check (clicked == 1, "and so does a click on the icon");
	nx_tray_free ();
	g_object_unref (panel);
	g_test_dbus_stop (bus);
	return fails != 0;
}
