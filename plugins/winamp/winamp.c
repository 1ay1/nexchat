/* SPDX-License-Identifier: MIT
 *
 * /WINAMP: Winamp's buttons, and what it's playing. It has a window of the
 * class "Winamp v1.x" that takes the messages of its SDK (wa_ipc.h).
 */

#include <windows.h>
#include <string.h>

#include "hexchat-plugin.h"

#define WM_WA_IPC     WM_USER
#define IPC_ISPLAYING 104 /* 1: playing, 3: paused, 0: stopped */

static hexchat_plugin *ph;

static const char usage[] = "Usage: WINAMP [play|pause|stop|next|prev|start], presses that button; without a word, says what is playing\n";

static const struct
{
	const char *word;
	int command; /* WM_COMMAND */
	const char *said;
} buttons[] = {
	{"PREV", 40044, "Winamp: back one song"},
	{"PLAY", 40045, "Winamp: on"},
	{"PAUSE", 40046, NULL},
	{"STOP", 40047, "Winamp: off"},
	{"NEXT", 40048, "Winamp: on to the next song"},
	{"START", 40154, "Winamp: from the first song"},
};

static void
say_song (HWND winamp)
{
	wchar_t title[1024], *start, *end, *next;
	char song[3072];

	if (!SendMessageW (winamp, WM_WA_IPC, 0, IPC_ISPLAYING))
	{
		hexchat_print (ph, "Winamp isn't playing anything");
		return;
	}
	if (!GetWindowTextW (winamp, title, 1024))
	{
		hexchat_print (ph, "Winamp doesn't say what it is playing");
		return;
	}

	/* "12. Artist - Song - Winamp [Paused]" */
	start = wcsstr (title, L". ");
	start = start ? start + 2 : title;
	for (end = NULL, next = start; (next = wcsstr (next, L" - Winamp")); next++)
		end = next;
	if (end)
		*end = 0;

	if (*start && WideCharToMultiByte (CP_UTF8, 0, start, -1, song, sizeof (song), NULL, NULL))
		hexchat_commandf (ph, "me is listening to %s", song);
	else
		hexchat_print (ph, "Winamp has no title for this song");
}

static int
winamp_cb (char *word[], char *word_eol[], void *userdata)
{
	HWND winamp = FindWindowW (L"Winamp v1.x", NULL);
	size_t i;

	if (!winamp)
	{
		hexchat_print (ph, "Winamp isn't running\n");
		return HEXCHAT_EAT_ALL;
	}
	if (!*word[2])
	{
		say_song (winamp);
		return HEXCHAT_EAT_ALL;
	}

	for (i = 0; i < sizeof (buttons) / sizeof (*buttons); i++)
	{
		if (_stricmp (buttons[i].word, word[2]))
			continue;
		SendMessageW (winamp, WM_COMMAND, buttons[i].command, 0);
		if (buttons[i].said)
			hexchat_print (ph, buttons[i].said);
		else /* PAUSE also goes on again */
			hexchat_print (ph, SendMessageW (winamp, WM_WA_IPC, 0, IPC_ISPLAYING) == 1 ? "Winamp: on" : "Winamp: on pause");
		return HEXCHAT_EAT_ALL;
	}

	hexchat_print (ph, usage);
	return HEXCHAT_EAT_ALL;
}

int
hexchat_plugin_init (hexchat_plugin *plugin_handle, char **name, char **desc, char **version, char *arg)
{
	ph = plugin_handle;
	*name = "Winamp";
	*desc = "Winamp plugin for nexchat";
	*version = "1.0";

	hexchat_hook_command (ph, "WINAMP", HEXCHAT_PRI_NORM, winamp_cb, usage, NULL);
	hexchat_command (ph, "MENU ADD \"Window/Tell the Song in Winamp\" \"WINAMP\"");
	hexchat_print (ph, "Winamp is ready: /WINAMP\n");
	return 1;
}

int
hexchat_plugin_deinit (void)
{
	hexchat_command (ph, "MENU DEL \"Window/Tell the Song in Winamp\"");
	hexchat_print (ph, "The Winamp plugin is unloaded\n");
	return 1;
}
