/* SPDX-License-Identifier: MIT */
/* The icon in the panel (Linux), the menu bar (macOS) or the notification
 * area (Windows). tray-*.c and mac.m show it; app/tray.cpp says what it shows. */
#ifndef NEXCHAT_GUI_TRAY_H
#define NEXCHAT_GUI_TRAY_H

#ifdef __cplusplus
extern "C" {
#endif

enum { NX_TRAY_QUIET, NX_TRAY_MESSAGE, NX_TRAY_HILIGHT };

typedef struct
{
	const char *label;		/* NULL: a separator */
	int id;
	int depth;					/* one more than the item before: in a menu of its */
	int on, off;				/* checked; greyed */
} nx_tray_item;

/* the platform's */
int  nx_tray_new (void);						/* 0: there's no tray here */
void nx_tray_free (void);
void nx_tray_set (int state, int count, const char *tooltip);
/* the main window, from a tray: 0 where the desktop doesn't let us */
int  nx_window_can_hide (void);
int  nx_window_hidden (void);
void nx_window_show (int show);				/* and in front */
/* Linux: what the click on the icon or on a notification gave, that lets the
   window come to the front (Wayland's activation token); take: "" = none */
void nx_window_token (const char *token);
const char *nx_window_token_take (void);

/* something was picked from outside a message: the program comes round to it */
void nx_loop_wake (void);

/* app/tray.cpp's */
const nx_tray_item *nx_tray_items (int *n);	/* the menu, as it is now */
void nx_tray_picked (int id);
void nx_tray_clicked (void);					/* a left click, where that isn't the menu */
int  nx_tray_quiet (void);						/* notifications are paused */
/* size x size, RGBA; good until the next call */
const unsigned char *nx_tray_pixels (int state, int *size);

#ifdef __cplusplus
}
#endif
#endif
