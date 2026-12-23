/* the terminal's start (nexchat --tui): see ../../nexchat/launch.c */

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"

#include "bridge.h"
#include "glue.h"

char *
nx_fe_setup (void)
{
	return NULL;	/* only asked when there's no window built in */
}

void
nx_ui_check (void)
{
	/* the pref accessors read the same fields as the struct (tests) */
	if (g_getenv ("NX_TUI_SELFTEST"))
	{
		int bad = 0;
		bad += nx_core_pref_int ("text_max_lines") != prefs.hex_text_max_lines;
		bad += nx_core_pref_int ("stamp_text") != (int) prefs.hex_stamp_text;
		bad += nx_core_pref_int ("gui_ulist_sort") != prefs.hex_gui_ulist_sort;
		bad += nx_core_pref_int ("gui_tab_newtofront") != prefs.hex_gui_tab_newtofront;
		bad += strcmp (nx_core_pref_str ("stamp_text_format"), prefs.hex_stamp_text_format) != 0;
		bad += strcmp (nx_core_pref_str ("irc_nick1"), prefs.hex_irc_nick1) != 0;
		fprintf (stderr, "nx-selftest prefs: %s\n", bad ? "FAIL" : "ok");
		if (bad)
			exit (3);
	}
	if (!isatty (STDIN_FILENO) || !isatty (STDOUT_FILENO))
	{
		fprintf (stderr, "nexchat --tui needs a terminal\n");
		exit (1);
	}
}
