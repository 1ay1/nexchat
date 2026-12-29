/* SPDX-License-Identifier: MIT */
/* lists.h: the conf files HexChat's Settings menu edits, for tools.cpp */
#ifndef NEXCHAT_GUI_LISTS_H
#define NEXCHAT_GUI_LISTS_H

#ifdef __cplusplus
extern "C" {
#endif

/* name + command lists, each its own file */
enum
{
	NX_LIST_REPLACE, NX_LIST_CTCP, NX_LIST_DLGBUTTONS, NX_LIST_URLHANDLERS,
	NX_LIST_COMMANDS, NX_LIST_BUTTONS, NX_LIST_POPUP, NX_LIST_USERMENU,
	NX_LISTS
};
int  nx_list_count (int which);
/* owned by the core, until the next nx_list_save */
void nx_list_get (int which, int i, const char **name, const char **cmd);
/* write the file and load it again; 0 if it couldn't be written */
int  nx_list_save (int which, const char *const *names, const char *const *cmds, int n);

/* Text Events (pevents.conf) */
int  nx_event_count (void);
void nx_event_get (int i, const char **name, const char **text);
/* what $k+1 is, NULL past the last */
const char *nx_event_arg (int i, int k);
/* 0 when text doesn't parse (nothing changes then) */
int  nx_event_set (int i, const char *text);
void nx_events_save (void);

/* sound.conf: the sound of event i ("" none) */
const char *nx_sound_get (int i);
void nx_sound_set (int i, const char *file);
void nx_sound_play (const char *file);

/* keybindings.conf from the editor's rows: accel, action, data 1, data 2 */
int  nx_keys_save (const char *const *cells, int rows);

/* colors.conf: colour i's own value, 0xRRGGBB, or -1 for the theme's */
#define NX_COLORS 42
int  nx_color_get (int i);
void nx_color_set (int i, int rgb);

/* About: what we run on, "name\tvalue" lines (desktop.c) */
const char *nx_about (void);

/* desktop.c */
int  nx_system_dark (void);
/* the desktop's own font for windows, "Family 11": what it's set to first,
   then what it falls back to (n = 0, 1, ...); NULL: no more. A family named
   may not be installed: the caller takes the first that is. */
const char *nx_system_font (int n);

/* a file in the config directory (g_free it: nx_core_gfree) */
char *nx_config_file (const char *name);

#ifdef __cplusplus
}
#endif

#endif
