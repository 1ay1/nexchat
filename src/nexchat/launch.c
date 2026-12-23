/* nexchat is one program with two UIs: a window (../fe-mayag), and with --tui,
 * or run as nexchat-tui, the terminal (../fe-maya). Here one is chosen; from
 * then on what the core tells "the UI" goes to that one (ui-calls.c, made by
 * ../fe-core/gen-ui.py). */

#include "config.h"

#include <stdio.h>

#include <glib.h>

#include "bridge.h"
#include "glue.h"

int
nx_fe_args_done (int tui, int argc, char *argv[])
{
	char *name = g_path_get_basename (argv[0]);

	if (g_str_has_prefix (name, "nexchat-tui"))
		tui = TRUE;
	g_free (name);
#ifndef HAVE_TUI
	if (tui)
	{
		fprintf (stderr, "nexchat: this one was built without the terminal UI\n");
		return 1;
	}
#endif
#ifndef HAVE_GUI
	tui = TRUE;
#endif
	nx_ui_is_tui = tui;
	return -1;
}
