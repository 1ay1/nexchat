/* nexchat --existing on Windows: dbus/dbus-client.c's job where there's no
 * D-Bus. The one that's running has a window that's never seen; the one
 * started with a link or a command finds it, hands them over (WM_COPYDATA)
 * and is done. */

#include "config.h"

#include <string.h>
#include <stdlib.h>
#include <windows.h>
#include <glib.h>

#include "hexchat.h"
#include "hexchatc.h"
#include "outbound.h"
#include "remote-win32.h"

#define REMOTE_CLASS L"nexchat-remote"
#define REMOTE_COMMANDS 0x6e786331	/* "nxc1": commands in UTF-8, each ending in a NUL */

/* not from the message itself: the sender waits for that */
static gboolean
run_command (gpointer cmd)
{
	session *sess = current_tab && is_session (current_tab) ? current_tab : sess_list ? sess_list->data : NULL;

	if (sess)
		handle_command (sess, cmd, FALSE);
	g_free (cmd);
	return G_SOURCE_REMOVE;
}

static LRESULT CALLBACK
remote_proc (HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	const COPYDATASTRUCT *data = (const COPYDATASTRUCT *) lp;
	const char *p, *end;

	if (msg != WM_COPYDATA)
		return DefWindowProcW (h, msg, wp, lp);
	if (!data || data->dwData != REMOTE_COMMANDS || !data->lpData || !data->cbData)
		return FALSE;
	p = data->lpData;
	end = p + data->cbData;
	if (end[-1])
		return FALSE;
	for (; p < end; p += strlen (p) + 1)
		if (*p && g_utf8_validate (p, -1, NULL))
			g_idle_add (run_command, g_strdup (p));
	return TRUE;
}

void
hexchat_remote_listen (void)
{
	WNDCLASSW wc = { 0 };

	wc.lpfnWndProc = remote_proc;
	wc.hInstance = GetModuleHandleW (NULL);
	wc.lpszClassName = REMOTE_CLASS;
	RegisterClassW (&wc);
	CreateWindowW (REMOTE_CLASS, L"nexchat", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
}

static void
add (GString *s, const char *before, const char *what)
{
	g_string_append (s, before);
	g_string_append (s, what);
	g_string_append_c (s, 0);
}

void
hexchat_remote (void)
{
	HWND there;
	DWORD pid = 0;
	DWORD_PTR taken = 0;
	COPYDATASTRUCT data;
	GString *s;
	int i;

	if (!arg_existing || !(arg_url || arg_urls || arg_command))
		return;

	arg_dont_autoconnect = TRUE;

	there = FindWindowExW (HWND_MESSAGE, NULL, REMOTE_CLASS, NULL);
	if (!there)
		return;

	s = g_string_new (NULL);
	if (arg_url)
		add (s, "url ", arg_url);
	else if (arg_command)
		add (s, "", arg_command);
	for (i = 0; arg_urls && arg_urls[i]; i++)
		add (s, "url ", arg_urls[i]);
	/* a link that was clicked is something to look at; Windows lets it come
	   to the front only if we, who were just started, say so */
	if (arg_url || arg_urls)
	{
		add (s, "", "gui focus");
		GetWindowThreadProcessId (there, &pid);
		AllowSetForegroundWindow (pid);
	}

	data.dwData = REMOTE_COMMANDS;
	data.cbData = (DWORD) s->len;
	data.lpData = s->str;
	if (SendMessageTimeoutW (there, WM_COPYDATA, 0, (LPARAM) &data, SMTO_ABORTIFHUNG, 5000, &taken) && taken)
		exit (0);
	/* it doesn't answer: this one opens them */
	g_string_free (s, TRUE);
}
