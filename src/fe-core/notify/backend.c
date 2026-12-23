/* desktop notifications, the backend for plugin-notification.c: the UI's
   nx_ui_notify shows them */

#include "config.h"

#include <string.h>
#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"
#include "../../common/outbound.h"
#include "../../common/server.h"
#include "../../common/util.h"

#include "notification-backend.h"
#include "bridge.h"

static notification_click_cb clicked;

int notification_backend_supported (void) { return 1; }
int notification_backend_init (const char **error) { return 1; }
void notification_backend_deinit (void) {}
void notification_backend_set_click (notification_click_cb cb) { clicked = cb; }
void notification_backend_withdraw (const char *tab) { nx_ui_notify_withdraw (tab); }

void
notification_backend_show (const char *title, const char *text)
{
	nx_ui_notify (title, text, NULL);
}

void
notification_backend_show_for (const char *title, const char *text, const char *tab)
{
	nx_ui_notify (title, text, tab);
}

void
nx_core_notification_picked (const char *tab, const char *reply)
{
	if (reply && *reply && tab)
	{
		/* answered in the notification: said there, the window stays where it is */
		char **f = g_strsplit (tab, "\t", 2);
		GSList *l;
		for (l = sess_list; f[0] && f[1] && l; l = l->next)
		{
			session *sess = l->data;
			const char *net = server_get_network (sess->server, TRUE);
			if (net && !g_ascii_strcasecmp (net, f[0]) && !g_ascii_strcasecmp (sess->channel, f[1]))
			{
				char *text = g_strdup (reply);
				handle_multiline (sess, text, TRUE, TRUE);
				g_free (text);
				break;
			}
		}
		g_strfreev (f);
		return;
	}
	if (clicked)
		clicked (tab);
	nx_ui_window (1);
}
