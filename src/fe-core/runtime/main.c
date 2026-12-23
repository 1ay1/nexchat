/* fe.h's startup and end, for every UI: the core calls these, and the UI is
 * nx_ui_check and nx_ui_run (bridge.h). */

#include "config.h"

#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"
#include "../../common/fe.h"
#include "../../common/plugin.h"

#include "bridge.h"
#include "loop.h"
#include "../notify/plugin-notification.h"

static gboolean done;

int
nx_core_done (void)
{
	return done;
}

void
fe_init (void)
{
	/* one window, tabs */
	prefs.hex_gui_tab_server = 1;
	nx_ui_check ();
}

void
fe_main (void)
{
	if (sess_list)
		plugin_add (sess_list->data, NULL, NULL, notification_plugin_init, notification_plugin_deinit, NULL, FALSE);
	nx_ui_run ();
	/* the UI ended by itself (a signal, a terminal that's gone): the core
	   still says goodbye and saves */
	if (!done)
		hexchat_exit ();
}

void
fe_cleanup (void)
{
}

void
fe_exit (void)
{
	done = TRUE;
	nx_loop_wake ();
}
