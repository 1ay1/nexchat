/* SPDX-License-Identifier: MIT
 *
 * /SYSINFO: says what this computer is. What it is comes from linux.c, mac.c
 * or windows.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hexchat-plugin.h"
#include "sysinfo.h"

#ifdef _WIN32
#define EXPORT /* sysinfo.def */
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#include <strings.h>
#define EXPORT __attribute__ ((visibility ("default")))
#endif

static hexchat_plugin *ph;

static const char usage[] =
	"Usage: SYSINFO [-o|-e] [client|os|cpu|ram|disk|vga|sound|ethernet|uptime], tells what this computer is; without a word, the main things on one line. -o says it in the channel, -e shows it to you only\n"
	"       SYSINFO LIST, the settings\n"
	"       SYSINFO SET <setting> [<value>], shows or changes one\n";

static int
sysinfo_client (char *out)
{
	snprintf (out, INFO_SIZE, "nexchat %s", hexchat_get_info (ph, "version"));
	return 1;
}

static const struct
{
	const char *name, *alias, *label;
	int (*get) (char *out);
	int hidden; /* not in the summary unless hide_<name> is set to 0 */
} infos[] = {
	{"client", NULL, "Client", sysinfo_client, 0},
	{"os", NULL, "OS", sysinfo_os, 0},
	{"cpu", NULL, "CPU", sysinfo_cpu, 0},
	{"memory", "ram", "Memory", sysinfo_memory, 0},
	{"storage", "disk", "Storage", sysinfo_storage, 0},
	{"vga", NULL, "VGA", sysinfo_vga, 0},
	{"sound", NULL, "Sound", sysinfo_sound, 1},
	{"ethernet", NULL, "Ethernet", sysinfo_ethernet, 1},
	{"uptime", NULL, "Uptime", sysinfo_uptime, 0},
};
#define INFOS (sizeof (infos) / sizeof (*infos))

/* ── for the systems' files ── */

void
add_text (char *out, const char *separator, const char *text)
{
	size_t len = strlen (out);

	snprintf (out + len, INFO_SIZE - len, "%s%s", len ? separator : "", text);
}

/* unit is 1000 for disks, as they're sold, and 1024 for memory */
static void
put_size (char *out, size_t size, double bytes, int unit)
{
	static const char *const names[2][6] = {
		{"B", "kB", "MB", "GB", "TB", "PB"},
		{"B", "KiB", "MiB", "GiB", "TiB", "PiB"},
	};
	int i = 0;

	while (bytes >= unit && i < 5)
	{
		bytes /= unit;
		i++;
	}
	snprintf (out, size, "%.1f %s", bytes, names[unit == 1024][i]);
}

int
put_cpu (char *out, const char *model, double mhz)
{
	if (mhz >= 1000)
		snprintf (out, INFO_SIZE, "%s, %.2f GHz", model, mhz / 1000);
	else if (mhz > 0)
		snprintf (out, INFO_SIZE, "%s, %.0f MHz", model, mhz);
	else
		snprintf (out, INFO_SIZE, "%s", model);
	return *model != 0;
}

int
put_memory (char *out, double total, double available, double swap_total, double swap_free)
{
	char a[32], b[32];

	put_size (a, sizeof (a), total, 1024);
	put_size (b, sizeof (b), available, 1024);
	snprintf (out, INFO_SIZE, "%s, %s free", a, b);
	if (swap_total > 0)
	{
		put_size (a, sizeof (a), swap_total, 1024);
		put_size (b, sizeof (b), swap_free, 1024);
		snprintf (out + strlen (out), INFO_SIZE - strlen (out), "; swap %s, %s free", a, b);
	}
	return total > 0;
}

int
put_storage (char *out, double total, double available)
{
	char used[32], all[32], left[32];

	put_size (used, sizeof (used), total - available, 1000);
	put_size (all, sizeof (all), total, 1000);
	put_size (left, sizeof (left), available, 1000);
	snprintf (out, INFO_SIZE, "%s of %s used, %s free", used, all, left);
	return total > 0;
}

int
put_uptime (char *out, long long seconds)
{
	long long days = seconds / 86400;
	int h = seconds / 3600 % 24, m = seconds / 60 % 60, s = seconds % 60;

	if (days >= 7)
		snprintf (out, INFO_SIZE, "%lldw %lldd %dh %dm %ds", days / 7, days % 7, h, m, s);
	else if (days)
		snprintf (out, INFO_SIZE, "%lldd %dh %dm %ds", days, h, m, s);
	else if (h)
		snprintf (out, INFO_SIZE, "%dh %dm %ds", h, m, s);
	else
		snprintf (out, INFO_SIZE, "%dm %ds", m, s);
	return seconds > 0;
}

/* ── settings ── */

/* The value of "announce" or "hide_<name>", -1 if there's no such setting */
static int
get_setting (const char *var)
{
	int value = hexchat_pluginpref_get_int (ph, var), preset = -1;
	size_t i;

	if (!strcmp (var, "announce"))
		preset = 1;
	for (i = 0; i < INFOS; i++)
	{
		if (!strncmp (var, "hide_", 5) && !strcmp (var + 5, infos[i].name))
			preset = infos[i].hidden;
	}
	return preset == -1 || value == -1 ? preset : value != 0;
}

static void
show_setting (const char *var)
{
	hexchat_printf (ph, "Sysinfo: %s = %d\n", var, get_setting (var));
}

static void
list_settings (void)
{
	char var[32];
	size_t i;

	show_setting ("announce");
	for (i = 0; i < INFOS; i++)
	{
		snprintf (var, sizeof (var), "hide_%s", infos[i].name);
		show_setting (var);
	}
}

static void
set_setting (const char *word, const char *value)
{
	char var[32];
	size_t i;

	for (i = 0; word[i] && i < sizeof (var) - 1; i++)
		var[i] = word[i] >= 'A' && word[i] <= 'Z' ? word[i] | 32 : word[i];
	var[i] = 0;

	if (!*var)
		hexchat_print (ph, "Sysinfo: the settings are announce (1: say it in the channel) and hide_os, hide_cpu and so on (1: leave it out of the summary). /SYSINFO LIST shows them all.\n");
	else if (get_setting (var) == -1)
		hexchat_print (ph, "Sysinfo: there is no such setting\n");
	else
	{
		if (*value)
			hexchat_pluginpref_set_int (ph, var, atoi (value) != 0 || !strcasecmp (value, "on") || !strcasecmp (value, "true") || !strcasecmp (value, "yes"));
		show_setting (var);
	}
}

/* ── the command ── */

static void
say (const char *text, int announce)
{
	/* only a channel or a private chat has someone to say it to */
	int type = hexchat_list_int (ph, NULL, "type");

	if (announce && (type == 2 || type == 3))
		hexchat_commandf (ph, "SAY %s", text);
	else
		hexchat_printf (ph, "%s\n", text);
}

static void
say_summary (int announce)
{
	char all[INFOS * (INFO_SIZE + 16)] = "", info[INFO_SIZE], var[32];
	size_t i, len;

	for (i = 0; i < INFOS; i++)
	{
		snprintf (var, sizeof (var), "hide_%s", infos[i].name);
		*info = 0;
		if (get_setting (var) || !infos[i].get (info))
			continue;
		len = strlen (all);
		snprintf (all + len, sizeof (all) - len, "%s%s: %s", len ? " \xE2\x80\xA2 " : "", infos[i].label, info);
	}
	say (all, announce);
}

static int
sysinfo_cb (char *word[], char *word_eol[], void *userdata)
{
	int announce = get_setting ("announce"), at = 2;
	char info[INFO_SIZE] = "", line[INFO_SIZE + 16];
	const char *what;
	size_t i;

	if (!strcasecmp (word[at], "-e") || !strcasecmp (word[at], "-o"))
	{
		announce = !strcasecmp (word[at], "-o");
		at++;
	}
	what = word[at];

	if (!*what)
		say_summary (announce);
	else if (!strcasecmp (what, "HELP"))
		hexchat_print (ph, usage);
	else if (!strcasecmp (what, "LIST"))
		list_settings ();
	else if (!strcasecmp (what, "SET"))
		set_setting (word[at + 1], word[at + 2]);
	else
	{
		for (i = 0; i < INFOS; i++)
		{
			if (!strcasecmp (what, infos[i].name) || (infos[i].alias && !strcasecmp (what, infos[i].alias)))
				break;
		}
		if (i == INFOS)
			hexchat_print (ph, "Sysinfo: that is nothing I can look up\n");
		else if (!infos[i].get (info))
			hexchat_print (ph, "Sysinfo: this system doesn't tell\n");
		else
		{
			snprintf (line, sizeof (line), "%s: %s", infos[i].label, info);
			say (line, announce);
		}
	}
	return HEXCHAT_EAT_ALL;
}

EXPORT int
hexchat_plugin_init (hexchat_plugin *plugin_handle, char **name, char **desc, char **version, char *arg)
{
	ph = plugin_handle;
	*name = "Sysinfo";
	*desc = "/SYSINFO tells what your computer is";
	*version = "2.0";

	hexchat_hook_command (ph, "SYSINFO", HEXCHAT_PRI_NORM, sysinfo_cb, usage, NULL);
	hexchat_command (ph, "MENU ADD \"Window/Tell About This Computer\" \"SYSINFO\"");
	hexchat_print (ph, "Sysinfo is loaded: /SYSINFO\n");
	return 1;
}

EXPORT int
hexchat_plugin_deinit (void)
{
	hexchat_command (ph, "MENU DEL \"Window/Tell About This Computer\"");
	hexchat_print (ph, "Sysinfo is unloaded\n");
	return 1;
}
