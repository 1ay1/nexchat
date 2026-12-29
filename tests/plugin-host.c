/* SPDX-License-Identifier: MIT
 * Every function a plugin can call, called: what isn't as it should be is a
 * line in the file it was given to write. tests/plugin-host.py loads it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#include "hexchat-plugin.h"

static hexchat_plugin *ph;
static FILE *out;
static int ticks, shown, raw, reentered;
static hexchat_hook *twice, *gone;
static int pipes[2] = {-1, -1};

#define CHECK(c) do { fprintf (out, "%s %s:%d %s\n", (c) ? "ok" : "FAIL", __func__, __LINE__, #c); fflush (out); } while (0)
static int is (const char *a, const char *b) { return a && b && !strcmp (a, b); }

static int
self_unhook (void *ud)
{
	hexchat_unhook (ph, gone);
	return 0;
}

static int
tick (void *ud)
{
	CHECK (is (ud, "tick"));
	if (++ticks < 3)
		return 1;
	hexchat_command (ph, "say ticked");
	return 0;
}

#ifndef _WIN32
static int
readable (int fd, int flags, void *ud)
{
	char c = 0;
	CHECK (fd == pipes[0] && (flags & HEXCHAT_FD_READ));
	CHECK (read (fd, &c, 1) == 1 && c == 'x');
	hexchat_command (ph, "say from the pipe");
	return 0;
}
#endif

/* /ptest one "two words" three: everything there is, from within a callback */
static int
ptest (char *word[], char *word_eol[], void *ud)
{
	const char *s = NULL;
	int n = -7;
	char buf[4096];
	hexchat_context *here = hexchat_get_context (ph);

	CHECK (is (word[1], "ptest") && is (word[2], "one") && is (word[3], "two words") && is (word[4], "three"));
	CHECK (is (word_eol[2], "one \"two words\" three") && is (word_eol[4], "three") && is (word[5], "") && is (word[31], ""));
	CHECK (is (ud, "data"));

	CHECK (is (hexchat_get_info (ph, "channel"), "#demo"));
	CHECK (hexchat_get_info (ph, "nick") && hexchat_get_info (ph, "network") && hexchat_get_info (ph, "server"));
	CHECK (hexchat_get_info (ph, "topic") && hexchat_get_info (ph, "configdir") && hexchat_get_info (ph, "libdirfs"));
	CHECK (hexchat_get_info (ph, "away") == NULL && hexchat_get_info (ph, "no such thing") == NULL);
	CHECK (strstr (hexchat_get_info (ph, "event_text Join"), "$1") != NULL);
	CHECK (hexchat_get_info (ph, "version") && hexchat_get_info (ph, "win_status") && is (hexchat_get_info (ph, "charset"), "UTF-8"));

	CHECK (hexchat_get_prefs (ph, "text_max_lines", &s, &n) == 2 && n > 0);
	CHECK (hexchat_get_prefs (ph, "input_command_char", &s, &n) == 1 && is (s, "/"));
	CHECK (hexchat_get_prefs (ph, "irc_logging", &s, &n) == 3);
	CHECK (hexchat_get_prefs (ph, "nonsense", &s, &n) == 0);
	CHECK (hexchat_get_prefs (ph, "id", &s, &n) == 2 && hexchat_get_prefs (ph, "state_cursor", &s, &n) == 2);

	CHECK (hexchat_nickcmp (ph, "Al[ce", "al{ce") == 0 && hexchat_nickcmp (ph, "a", "b") < 0);

	CHECK (hexchat_find_context (ph, NULL, "#DEMO") == here && hexchat_find_context (ph, NULL, "#nowhere") == NULL);
	CHECK (hexchat_find_context (ph, hexchat_get_info (ph, "network"), "#demo") == here);
	CHECK (hexchat_find_context (ph, "no network", NULL) == NULL);
	CHECK (hexchat_set_context (ph, (hexchat_context *) 0x1234560) == 0 && hexchat_set_context (ph, NULL) == 0);
	CHECK (hexchat_set_context (ph, here) == 1);

	{
		hexchat_list *l = hexchat_list_get (ph, "channels");
		int found = 0;
		CHECK (l != NULL);
		while (hexchat_list_next (ph, l))
			if (is (hexchat_list_str (ph, l, "channel"), "#demo"))
			{
				found++;
				CHECK ((hexchat_context *) hexchat_list_str (ph, l, "context") == here);
				CHECK (hexchat_list_int (ph, l, "type") == 2 && (hexchat_list_int (ph, l, "flags") & 9) == 9);
				CHECK (hexchat_list_int (ph, l, "users") > 1 && strchr (hexchat_list_str (ph, l, "nickprefixes"), '@'));
			}
		CHECK (found == 1);
		CHECK (hexchat_list_str (ph, l, "channel") != NULL || found);
		hexchat_list_free (ph, l);
		CHECK (is (hexchat_list_str (ph, NULL, "channel"), "#demo"));   /* no list: here */

		l = hexchat_list_get (ph, "users");
		found = 0;
		while (l && hexchat_list_next (ph, l))
			if (hexchat_list_str (ph, l, "nick") && hexchat_list_int (ph, l, "away") >= 0 && hexchat_list_time (ph, l, "lasttalk") >= 0)
				found++;
		CHECK (found > 1);
		hexchat_list_free (ph, l);
		for (n = 0; hexchat_list_fields (ph, "lists")[n]; n++)
		{
			const char *name = hexchat_list_fields (ph, "lists")[n];
			CHECK (hexchat_list_fields (ph, name) != NULL);
			l = hexchat_list_get (ph, name);
			CHECK (l != NULL);
			hexchat_list_free (ph, l);
		}
		CHECK (hexchat_list_get (ph, "nonsense") == NULL && hexchat_list_fields (ph, "nonsense") == NULL);
	}

	{
		char *plain = hexchat_strip (ph, "\00304red\003 \002bold\017", -1, 3);
		CHECK (is (plain, "red bold"));
		hexchat_free (ph, plain);
		plain = hexchat_strip (ph, "\002bold\017 and more", 6, 2);
		CHECK (is (plain, "bold"));
		hexchat_free (ph, plain);
	}

	CHECK (hexchat_pluginpref_set_str (ph, "text", "two\nlines \\ \"q\" \303\251") && hexchat_pluginpref_set_int (ph, "number", -42));
	CHECK (hexchat_pluginpref_get_str (ph, "text", buf) && is (buf, "two\nlines \\ \"q\" \303\251"));
	CHECK (hexchat_pluginpref_get_int (ph, "number") == -42 && hexchat_pluginpref_get_int (ph, "none") == -1);
	CHECK (hexchat_pluginpref_list (ph, buf) && is (buf, "text,number,"));
	CHECK (hexchat_pluginpref_set_str (ph, "text", " > ") && hexchat_pluginpref_get_str (ph, "text", buf) && is (buf, " > "));
	CHECK (hexchat_pluginpref_delete (ph, "text") && !hexchat_pluginpref_get_str (ph, "text", buf));

	shown = 0;
	CHECK (hexchat_emit_print (ph, "Channel Message", "robot", "shown as a message", NULL) == 1 && shown == 1);
	CHECK (hexchat_emit_print (ph, "No Such Event", "x", NULL) == 0);
	{
		hexchat_event_attrs *a = hexchat_event_attrs_create (ph);
		a->server_time_utc = 1000000000;
		CHECK (hexchat_emit_print_attrs (ph, a, "Channel Message", "robot", "eat me", NULL) == 1);
		hexchat_event_attrs_free (ph, a);
	}

	{
		const char *who[] = {"alice", "bob", "carol", "dave", "erin"};
		hexchat_send_modes (ph, who, 5, 2, '+', 'v');
	}
	hexchat_printf (ph, "%s\t%d plain lines", "PTEST", 1);
	hexchat_commandf (ph, "say %s", "a command from a plugin");

	/* by the time a command returns, what it did is done */
	hexchat_command (ph, "query -nofocus plugintab");
	CHECK (hexchat_find_context (ph, NULL, "plugintab") != NULL);
	hexchat_set_context (ph, hexchat_find_context (ph, NULL, "plugintab"));
	CHECK (is (hexchat_get_info (ph, "channel"), "plugintab") && hexchat_list_int (ph, NULL, "type") == 3);
	hexchat_command (ph, "close");
	CHECK (hexchat_get_context (ph) == NULL && hexchat_get_info (ph, "channel") == NULL);
	hexchat_print (ph, "to nowhere");
	hexchat_command (ph, "say to nowhere");
	hexchat_set_context (ph, here);

	hexchat_hook_timer (ph, 30, tick, "tick");
	gone = hexchat_hook_timer (ph, 20, self_unhook, NULL);
#ifndef _WIN32
	CHECK (pipe (pipes) == 0);
	hexchat_hook_fd (ph, pipes[0], HEXCHAT_FD_READ, readable, NULL);
	CHECK (write (pipes[1], "x", 1) == 1);
#endif
	fprintf (out, "done\n");
	fflush (out);
	return HEXCHAT_EAT_ALL;
}

static int
again (char *word[], char *word_eol[], void *ud)
{
	if (++reentered < 200)
		hexchat_command (ph, "ploop");   /* for ever, if it's let */
	return HEXCHAT_EAT_ALL;
}

static int
saying (char *word[], char *word_eol[], void *ud)
{
	if (!is (word[1], "swallow"))
		return HEXCHAT_EAT_NONE;
	CHECK (is (word_eol[1], "swallow this"));
	return HEXCHAT_EAT_ALL;
}

static int
message (char *word[], hexchat_event_attrs *attrs, void *ud)
{
	shown++;
	if (is (word[2], "eat me"))
	{
		CHECK (is (word[0], "Channel Message") && is (word[1], "robot") && attrs->server_time_utc == 1000000000);
		return HEXCHAT_EAT_HEXCHAT;
	}
	return HEXCHAT_EAT_NONE;
}

static int
second (char *word[], void *ud)
{
	return HEXCHAT_EAT_NONE;
}

static int
privmsg (char *word[], char *word_eol[], hexchat_event_attrs *attrs, void *ud)
{
	CHECK (word[1][0] == ':' && is (word[2], "PRIVMSG") && word_eol[3][0]);
	return strstr (word_eol[4], "from the server, eaten") ? HEXCHAT_EAT_ALL : HEXCHAT_EAT_NONE;
}

static int
any_line (char *word[], char *word_eol[], void *ud)
{
	raw++;
	return HEXCHAT_EAT_NONE;
}

static int
opened (char *word[], void *ud)
{
	fprintf (out, "%s %s\n", word[0], hexchat_get_info (ph, "channel") ? hexchat_get_info (ph, "channel") : "?");
	fflush (out);
	return HEXCHAT_EAT_NONE;
}

void
hexchat_plugin_get_info (char **name, char **desc, char **version, void **reserved)
{
	*name = "ptest";
	*desc = "Tests the host";
	*version = "1.0";
}

int
hexchat_plugin_init (hexchat_plugin *handle, char **name, char **desc, char **version, char *arg)
{
	const char *path = getenv ("PTEST_OUT");
	ph = handle;
	hexchat_plugin_get_info (name, desc, version, NULL);
	out = path ? fopen (path, "w") : NULL;
	if (!out)
		return 0;
	CHECK (is (arg, "an argument"));
	hexchat_hook_command (ph, "PTEST", HEXCHAT_PRI_NORM, ptest, "Usage: /ptest, to test", "data");
	hexchat_hook_command (ph, "ploop", HEXCHAT_PRI_NORM, again, NULL, NULL);
	hexchat_hook_command (ph, "", HEXCHAT_PRI_NORM, saying, NULL, NULL);
	hexchat_hook_print_attrs (ph, "Channel Message", HEXCHAT_PRI_NORM, message, NULL);
	twice = hexchat_hook_print (ph, "Channel Message", HEXCHAT_PRI_LOW, second, "mine");
	CHECK (is (hexchat_unhook (ph, twice), "mine") && hexchat_unhook (ph, twice) == NULL);
	hexchat_hook_server_attrs (ph, "PRIVMSG", HEXCHAT_PRI_NORM, privmsg, NULL);
	hexchat_hook_server (ph, "RAW LINE", HEXCHAT_PRI_NORM, any_line, NULL);
	hexchat_hook_print (ph, "Open Context", HEXCHAT_PRI_NORM, opened, NULL);
	hexchat_hook_print (ph, "Close Context", HEXCHAT_PRI_NORM, opened, NULL);
	hexchat_hook_print (ph, "Focus Tab", HEXCHAT_PRI_NORM, opened, NULL);
	hexchat_print (ph, "ptest is loaded");
	return 1;
}

int
hexchat_plugin_deinit (hexchat_plugin *handle)
{
	CHECK (reentered < 200);
	CHECK (raw > 0 && ticks == 3);
	fprintf (out, "unloaded\n");
	fclose (out);
	return 1;
}
