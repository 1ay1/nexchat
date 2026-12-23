/* desktop.c: what the GUI asks of the desktop (lists.h's last part) */

#include "config.h"

#include <string.h>
#include <glib.h>
#include <gio/gio.h>

#ifdef USE_OPENSSL
#include <openssl/crypto.h>
#endif

#ifdef __APPLE__
#include <sys/sysctl.h>
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif
#ifdef WIN32
#include <windows.h>
#endif

#include "lists.h"
#include "tray.h"
#include "bridge.h"
#include "glue.h"
#ifdef __APPLE__
#include "mac.h"
#endif

/* the system's dark mode, asked again whenever the window gets the focus */
int
nx_system_dark (void)
{
#if defined(__APPLE__)
	CFPropertyListRef v;
	int dark = 0;

	CFPreferencesAppSynchronize (kCFPreferencesAnyApplication);
	v = CFPreferencesCopyAppValue (CFSTR ("AppleInterfaceStyle"), kCFPreferencesAnyApplication);
	if (v)
	{
		dark = CFGetTypeID (v) == CFStringGetTypeID ()
			&& CFStringCompare (v, CFSTR ("Dark"), 0) == kCFCompareEqualTo;
		CFRelease (v);
	}
	return dark;
#elif defined(WIN32)
	DWORD light = 1, size = sizeof light;

	RegGetValueA (HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
					  "AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
	return !light;
#else
	/* what every desktop answers: 1 is dark */
	GDBusConnection *bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
	GVariant *r, *v = NULL;
	guint32 scheme = 0;

	if (!bus)
		return 0;
	r = g_dbus_connection_call_sync (bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
												"org.freedesktop.portal.Settings", "Read",
												g_variant_new ("(ss)", "org.freedesktop.appearance", "color-scheme"),
												G_VARIANT_TYPE ("(v)"), G_DBUS_CALL_FLAGS_NONE, 200, NULL, NULL);
	if (r)
	{
		g_variant_get (r, "(v)", &v);
		while (g_variant_is_of_type (v, G_VARIANT_TYPE_VARIANT))
		{
			GVariant *in = g_variant_get_variant (v);
			g_variant_unref (v);
			v = in;
		}
		if (g_variant_is_of_type (v, G_VARIANT_TYPE_UINT32))
			scheme = g_variant_get_uint32 (v);
		g_variant_unref (v);
		g_variant_unref (r);
	}
	g_object_unref (bus);
	return scheme == 1;
#endif
}

void
nx_ui_notify_withdraw (const char *tab)
{
#ifdef __APPLE__
	nx_mac_unnotify (tab);
#endif
}

void
nx_ui_notify (const char *title, const char *body, const char *tab)
{
	/* a test isn't the user's business */
	if (nx_tray_quiet () || g_getenv ("NEXCHAT_SELFTEST") || g_getenv ("NEXCHAT_SHOT"))
		return;
#ifndef WIN32
	/* the text goes in as arguments, never as part of a script: it's from
	   the network */
#ifdef __APPLE__
	if (nx_mac_notify (title ? title : "", body ? body : "", tab ? tab : ""))
		return;
	/* not run from its bundle: by script */
	const char *argv[] = {"/usr/bin/osascript",
		"-e", "on run argv",
		"-e", "display notification (item 2 of argv) with title (item 1 of argv)",
		"-e", "end run", "--", title ? title : "", body ? body : "", NULL};
#else
	const char *argv[] = {"notify-send", "--app-name=nexchat", "--", title ? title : "", body ? body : "", NULL};
#endif
	g_spawn_async (NULL, (char **) argv, NULL,
						G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
						NULL, NULL, NULL, NULL);
#endif
}

#ifdef __APPLE__
extern void NSBeep (void);
#endif

void
nx_ui_bell (void)
{
#if defined(__APPLE__)
	NSBeep ();
#elif defined(WIN32)
	MessageBeep (MB_OK);
#else
	/* not every system has the sounds: then there's no beep, and that's no
	   reason for an error window */
	const char *bell = "/usr/share/sounds/freedesktop/stereo/bell.oga";

	if (g_file_test (bell, G_FILE_TEST_EXISTS))
		nx_sound_play (bell);
#endif
}

void
nx_ui_flash (void)
{
#ifdef __APPLE__
	nx_mac_attention ();
#else
	nx_ui_bell ();
#endif
}

int
nx_ui_choose_file (const char *title, const char *initial, int flags, nx_files_done done, void *ud)
{
#ifdef __APPLE__
	/* a test has nobody to choose one */
	if (g_getenv ("NEXCHAT_SELFTEST") || g_getenv ("NEXCHAT_SHOT"))
		return 0;
	nx_mac_choose_file (title, initial, flags, done, ud);
	return 1;
#else
	return 0;
#endif
}

#ifdef __APPLE__
static void
set_path (const char *var, const char *res, const char *sub)
{
	char *p;

	if (g_getenv (var))
		return;
	p = g_build_filename (res, sub, NULL);
	g_setenv (var, p, TRUE);
	g_free (p);
}

/* The bundled OpenSSL looks for trusted roots where Homebrew keeps them,
   which a Mac without Homebrew doesn't have: every TLS server would fail to
   verify. Hand it the system's own, the ones Safari trusts, written out once
   per launch. */
static void
system_roots (void)
{
	CFArrayRef roots = NULL;
	GString *pem;
	CFIndex i;

	if (g_getenv ("SSL_CERT_FILE"))
		return;
	if (SecTrustCopyAnchorCertificates (&roots) != errSecSuccess || !roots)
		return;
	pem = g_string_new (NULL);
	for (i = 0; i < CFArrayGetCount (roots); i++)
	{
		CFDataRef der = SecCertificateCopyData ((SecCertificateRef) CFArrayGetValueAtIndex (roots, i));
		char *b64;
		gsize j, len;

		if (!der)
			continue;
		b64 = g_base64_encode (CFDataGetBytePtr (der), CFDataGetLength (der));
		len = strlen (b64);
		g_string_append (pem, "-----BEGIN CERTIFICATE-----\n");
		for (j = 0; j < len; j += 64)
		{
			g_string_append_len (pem, b64 + j, MIN (64, len - j));
			g_string_append_c (pem, '\n');
		}
		g_string_append (pem, "-----END CERTIFICATE-----\n");
		g_free (b64);
		CFRelease (der);
	}
	CFRelease (roots);
	if (pem->len)
	{
		char *dir = g_build_filename (g_get_user_cache_dir (), "nexchat", NULL);
		char *file = g_build_filename (dir, "roots.pem", NULL);

		g_mkdir_with_parents (dir, 0700);
		if (g_file_set_contents (file, pem->str, pem->len, NULL))
			g_setenv ("SSL_CERT_FILE", file, TRUE);
		g_free (file);
		g_free (dir);
	}
	g_string_free (pem, TRUE);
}

/* Contents/Resources when we're run from nexchat.app, else NULL */
static char *
bundle_resources (void)
{
	CFBundleRef bundle = CFBundleGetMainBundle ();
	CFURLRef url = bundle ? CFBundleCopyResourcesDirectoryURL (bundle) : NULL;
	char path[4096];
	gboolean ok;

	if (!url)
		return NULL;
	ok = CFURLGetFileSystemRepresentation (url, TRUE, (UInt8 *) path, sizeof path);
	CFRelease (url);
	return ok && g_str_has_suffix (path, ".app/Contents/Resources") ? g_strdup (path) : NULL;
}
#endif

const char *
nx_about (void)
{
	static char *text;

	if (!text)
	{
		char *os = g_get_os_info (G_OS_INFO_KEY_PRETTY_NAME);
#ifdef __APPLE__
		char ver[32];	/* GLib doesn't know the Mac's */
		size_t len = sizeof ver;

		if (!os && sysctlbyname ("kern.osproductversion", ver, &len, NULL, 0) == 0)
			os = g_strdup_printf ("macOS %s", ver);
#endif
		text = g_strdup_printf ("System\t%s\nGLib\t%u.%u.%u"
#ifdef USE_OPENSSL
										"\nTLS\t%s"
#endif
										, os ? os : "Unknown", glib_major_version, glib_minor_version, glib_micro_version
#ifdef USE_OPENSSL
										, OpenSSL_version (OPENSSL_VERSION)
#endif
										);
		g_free (os);
	}
	return text;
}

/* bundle_setup: everything nexchat.app carries is found in the app itself */
char *
nx_fe_setup (void)
{
#ifdef __APPLE__
	char *res = bundle_resources (), *locale;

	if (!res)
		return NULL;
	set_path ("NEXCHAT_LIBDIR", res, "lib/nexchat/plugins");
	set_path ("OPENSSL_MODULES", res, "lib/ossl-modules");
	system_roots ();
	locale = g_build_filename (res, "share", "locale", NULL);
	g_free (res);
	return locale;
#else
	return NULL;
#endif
}
