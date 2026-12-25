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
#if !defined(__APPLE__) && !defined(WIN32)
#include "dbus.h"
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
	return nx_dbus_dark ();
#endif
}

#if !defined(__APPLE__) && !defined(WIN32)
static GPtrArray *font_cands;

/* "Noto Sans 10" (GTK), "Noto Sans, 10", or KDE's "Noto Sans,10,-1,5,400,0,..." */
static void
font_cand (const char *s)
{
	char *copy, *comma;

	if (!s)
		return;
	copy = g_strstrip (g_strdup (s));
	if (copy[0] == '"' || copy[0] == '\'')
	{
		gsize n = strlen (copy);

		if (n > 1 && copy[n - 1] == copy[0])
			copy[n - 1] = 0;
		memmove (copy, copy + 1, strlen (copy));
	}
	comma = strchr (copy, ',');
	if (comma)
	{
		double pt = g_ascii_strtod (comma + 1, NULL);
		char size[G_ASCII_DTOSTR_BUF_SIZE];

		*comma = 0;
		g_strchomp (copy);
		if (*copy)
			g_ptr_array_add (font_cands, pt > 0 ? g_strdup_printf ("%s %s", copy, g_ascii_dtostr (size, sizeof size, pt))
															 : g_strdup (copy));
	}
	else if (*copy)
		g_ptr_array_add (font_cands, g_strdup (copy));
	g_free (copy);
}

/* key's value in [group] of an ini file under the config directory. Read by
   hand: KDE's files have keys GKeyFile won't take */
static void
font_from_ini (const char *file, const char *group, const char *key)
{
	char *path = g_build_filename (g_get_user_config_dir (), file, NULL), *text = NULL;

	if (g_file_get_contents (path, &text, NULL, NULL))
	{
		char **lines = g_strsplit (text, "\n", 0);
		char *head = g_strdup_printf ("[%s]", group);
		gsize klen = strlen (key);
		gboolean in = FALSE;
		int i;

		for (i = 0; lines[i]; i++)
		{
			char *l = g_strstrip (lines[i]);

			if (l[0] == '[')
				in = !strcmp (l, head);
			else if (in && !strncmp (l, key, klen))
			{
				const char *v = l + klen;

				while (*v == ' ')
					v++;
				if (*v == '=')
					font_cand (v + 1);
			}
		}
		g_free (head);
		g_strfreev (lines);
		g_free (text);
	}
	g_free (path);
}

/* GNOME's setting, which most other desktops' tools write too: the one the
   user made, or the desktop's own */
static void
font_from_gsettings (gboolean users)
{
	GSettingsSchemaSource *src = g_settings_schema_source_get_default ();
	GSettingsSchema *schema = src ? g_settings_schema_source_lookup (src, "org.gnome.desktop.interface", TRUE) : NULL;

	if (!schema)
		return;
	if (g_settings_schema_has_key (schema, "font-name"))
	{
		GSettings *gs = g_settings_new ("org.gnome.desktop.interface");
		GVariant *v = users ? g_settings_get_user_value (gs, "font-name") : g_settings_get_value (gs, "font-name");

		if (v)
		{
			if (g_variant_is_of_type (v, G_VARIANT_TYPE_STRING))
				font_cand (g_variant_get_string (v, NULL));
			g_variant_unref (v);
		}
		g_object_unref (gs);
	}
	g_settings_schema_unref (schema);
}

/* what fontconfig gives for "sans-serif": the last word on a desktop that
   says nothing */
static void
font_from_fontconfig (void)
{
	const char *argv[] = {"fc-match", "-f", "%{family[0]}", "sans-serif", NULL};
	char *out = NULL;

	if (g_spawn_sync (NULL, (char **) argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
							&out, NULL, NULL, NULL) && out)
		font_cand (out);
	g_free (out);
}
#endif

const char *
nx_system_font (int n)
{
#if defined(__APPLE__) || defined(WIN32)
	/* the system's is the one mayag starts with there */
	return NULL;
#else
	static gboolean asked_fontconfig;

	/* a test draws the same on every machine */
	if ((g_getenv ("NEXCHAT_SELFTEST") || g_getenv ("NEXCHAT_SHOT")) && !g_getenv ("NEXCHAT_SYSTEM_FONT"))
		return NULL;
	if (!font_cands)
	{
		const char *desktop = g_getenv ("XDG_CURRENT_DESKTOP");

		font_cands = g_ptr_array_new_with_free_func (g_free);
		if (desktop && strstr (desktop, "KDE"))
			font_from_ini ("kdeglobals", "General", "font");
		font_from_gsettings (TRUE);
		font_from_ini ("gtk-4.0/settings.ini", "Settings", "gtk-font-name");
		font_from_ini ("gtk-3.0/settings.ini", "Settings", "gtk-font-name");
		if (!desktop || !strstr (desktop, "KDE"))
			font_from_ini ("kdeglobals", "General", "font");
		font_from_gsettings (FALSE);
	}
	if (n >= (int) font_cands->len && !asked_fontconfig)
	{
		asked_fontconfig = TRUE;
		font_from_fontconfig ();
	}
	return n >= 0 && n < (int) font_cands->len ? font_cands->pdata[n] : NULL;
#endif
}

void
nx_ui_notify_withdraw (const char *tab)
{
#if defined(__APPLE__)
	nx_mac_unnotify (tab);
#elif !defined(WIN32)
	nx_dbus_unnotify (tab);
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
	/* the desktop's own service; without one, whatever notify-send finds */
	if (nx_dbus_notify (title, body, tab))
		return;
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
#if defined(__APPLE__) || !defined(WIN32)
	/* a test has nobody to choose one */
	if (g_getenv ("NEXCHAT_SELFTEST") || g_getenv ("NEXCHAT_SHOT"))
		return 0;
#endif
#if defined(__APPLE__)
	nx_mac_choose_file (title, initial, flags, done, ud);
	return 1;
#elif !defined(WIN32)
	/* the desktop's chooser, through its portal; none: a path is typed */
	return nx_dbus_choose_file (title, initial, flags, done, ud);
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

/* bundle_setup: everything nexchat.app carries is found in the app itself,
   and on Windows in the folder it was installed or unzipped to */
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
#elif defined(WIN32)
	/* what was compiled in is where it was built */
	char *top = g_win32_get_package_installation_directory_of_module (NULL), *plugins, *locale;

	if (!top)
		return NULL;
	plugins = g_build_filename (top, "lib", "nexchat", "plugins", NULL);
	if (g_file_test (plugins, G_FILE_TEST_IS_DIR))
		g_setenv ("NEXCHAT_LIBDIR", plugins, FALSE);
	g_free (plugins);
	locale = g_build_filename (top, "share", "locale", NULL);
	g_free (top);
	if (!g_file_test (locale, G_FILE_TEST_IS_DIR))
		g_clear_pointer (&locale, g_free);
	return locale;
#else
	return NULL;
#endif
}
