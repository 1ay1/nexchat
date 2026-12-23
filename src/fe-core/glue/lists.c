/* lists.c: the conf files HexChat's Settings menu edits (lists.h) */

#include "config.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#ifdef WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <glib.h>

#include "../../common/hexchat.h"
#include "../../common/hexchatc.h"
#include "../../common/cfgfiles.h"
#include "../../common/text.h"
#include "../../common/util.h"

#include "lists.h"
#include "bridge.h"

extern struct text_event te[];
extern char *pntevts_text[];
extern char *pntevts[];
extern char *sound_files[];

static const struct { GSList **list; const char *file; } lists[NX_LISTS] = {
	{&replace_list, "replace.conf"},
	{&ctcp_list, "ctcpreply.conf"},
	{&dlgbutton_list, "dlgbuttons.conf"},
	{&urlhandler_list, "urlhandlers.conf"},
	{&command_list, "commands.conf"},
	{&button_list, "buttons.conf"},
	{&popup_list, "popup.conf"},
	{&usermenu_list, "usermenu.conf"},
};

int
nx_list_count (int which)
{
	return g_slist_length (*lists[which].list);
}

void
nx_list_get (int which, int i, const char **name, const char **cmd)
{
	struct popup *pop = g_slist_nth_data (*lists[which].list, i);

	*name = pop ? pop->name : "";
	*cmd = pop && pop->cmd ? pop->cmd : "";
}

/* one line of the file: a pasted line break would start another key */
static void
put (GString *out, const char *key, const char *value)
{
	char *v = g_strdelimit (g_strdup (value), "\r\n", ' ');

	g_string_append_printf (out, "%s %s\n", key, v);
	g_free (v);
}

int
nx_list_save (int which, const char *const *names, const char *const *cmds, int n)
{
	GString *out = g_string_new (NULL);
	char *path = nx_config_file (lists[which].file);
	gboolean ok;
	int i;

	for (i = 0; i < n; i++)
	{
		put (out, "NAME", names[i]);
		put (out, "CMD", cmds[i]);
		g_string_append_c (out, '\n');
	}
	/* a new file, then a rename: a full disk can't leave half a list */
	ok = g_file_set_contents (path, out->str, out->len, NULL);
	g_string_free (out, TRUE);
	g_free (path);
	if (!ok)
		return 0;
	list_free (lists[which].list);
	list_loadconf ((char *) lists[which].file, lists[which].list, 0);
	nx_ui_menus_changed ();
	return 1;
}

int
nx_event_count (void)
{
	return NUM_XP;
}

void
nx_event_get (int i, const char **name, const char **text)
{
	*name = te[i].name;
	*text = pntevts_text[i];
}

const char *
nx_event_arg (int i, int k)
{
	/* bit 7 marks text already translated (text.c) */
	if (k < 0 || k >= (te[i].num_args & 0x7f) || !te[i].help || !te[i].help[k])
		return NULL;
	return _(te[i].help[k]);
}

int
nx_event_set (int i, const char *text)
{
	char *built = NULL;
	int max;

	if (pevt_build_string (text, &built, &max) != 0)
		return 0;
	if (max > (te[i].num_args & 0x7f))	/* a $4 the event doesn't have */
	{
		g_free (built);
		return 0;
	}
	g_free (pntevts_text[i]);
	pntevts_text[i] = g_strdup (text);
	g_free (pntevts[i]);
	pntevts[i] = built;
	return 1;
}

void
nx_events_save (void)
{
	pevent_save (NULL);
}

const char *
nx_sound_get (int i)
{
	return sound_files[i] ? sound_files[i] : "";
}

void
nx_sound_set (int i, const char *file)
{
	g_free (sound_files[i]);
	sound_files[i] = g_strdelimit (g_strdup (file), "\r\n", ' ');
	sound_save ();
}

void
nx_sound_play (const char *file)
{
	sound_play (file, FALSE);
}

int
nx_keys_save (const char *const *cells, int rows)
{
	GString *out = g_string_new ("# HexChat key bindings config file\n\n");
	char *path = nx_config_file ("keybindings.conf");
	gboolean ok;
	int i, k;

	for (i = 0; i < rows; i++, cells += 4)
	{
		g_string_append_printf (out, "ACCEL=%s\n%s\n", cells[0], cells[1]);
		for (k = 1; k <= 2; k++)
		{
			char *d = g_strdelimit (g_strdup (cells[k + 1]), "\r\n", ' ');
			if (*d)
				g_string_append_printf (out, "D%d:%s\n", k, d);
			else
				g_string_append_printf (out, "D%d!\n", k);
			g_free (d);
		}
		g_string_append_c (out, '\n');
	}
	ok = g_file_set_contents (path, out->str, out->len, NULL);
	g_string_free (out, TRUE);
	g_free (path);
	nx_core_keybinds_default ();
	return ok;
}

/* ── colors.conf ───────────────────────────────────────────────────── */

static int colors[NX_COLORS];
static char *color_rest;	/* the file's other lines ("scheme = ..."), kept */

static void
colors_load (void)
{
	static gboolean loaded;
	char *path, *text = NULL, **lines, **l;
	GString *rest;
	int i;

	if (loaded)
		return;
	loaded = TRUE;
	for (i = 0; i < NX_COLORS; i++)
		colors[i] = -1;
	path = nx_config_file ("colors.conf");
	rest = g_string_new (NULL);
	if (g_file_get_contents (path, &text, NULL, NULL))
	{
		lines = g_strsplit (text, "\n", -1);
		for (l = lines; *l; l++)
		{
			unsigned r, g, b;
			int n;

			if (sscanf (*l, "color_%d = %4x %4x %4x", &n, &r, &g, &b) == 4)
			{
				/* 0-31 are themselves, the interface's start at 256 */
				if (n >= 256)
					n = n - 256 + 32;
				if (n >= 0 && n < NX_COLORS)
					colors[n] = (r >> 8) << 16 | (g >> 8) << 8 | b >> 8;
			}
			else if (**l)
				g_string_append_printf (rest, "%s\n", *l);
		}
		g_strfreev (lines);
		g_free (text);
	}
	g_free (path);
	color_rest = g_string_free (rest, FALSE);
}

int
nx_color_get (int i)
{
	colors_load ();
	return i >= 0 && i < NX_COLORS ? colors[i] : -1;
}

void
nx_color_set (int i, int rgb)
{
	GString *out;
	char *path;

	colors_load ();
	if (i < 0 || i >= NX_COLORS)
		return;
	colors[i] = rgb;
	out = g_string_new (color_rest);
	for (i = 0; i < NX_COLORS; i++)
		if (colors[i] >= 0)
			g_string_append_printf (out, "color_%d = %04x %04x %04x\n", i < 32 ? i : i - 32 + 256,
											(colors[i] >> 16 & 255) * 257, (colors[i] >> 8 & 255) * 257, (colors[i] & 255) * 257);
	path = nx_config_file ("colors.conf");
	g_file_set_contents (path, out->str, out->len, NULL);
	g_free (path);
	g_string_free (out, TRUE);
}

char *
nx_config_file (const char *name)
{
	return g_build_filename (get_xdir (), name, NULL);
}
