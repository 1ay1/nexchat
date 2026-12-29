/* SPDX-License-Identifier: MIT */
/* mac.h: how a Mac app behaves. mac.m watches the system,
   ../../next/desktop-mac.cpp does what nexchat does about it. */
#ifndef NEXCHAT_GUI_MAC_H
#define NEXCHAT_GUI_MAC_H

#include "bridge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* mac.m; once the window is up */
void nx_mac_install (void);
void nx_mac_badge (int count);			/* the Dock icon's, 0 for none */
void nx_mac_look (int dark, unsigned rgb);	/* the title bar, sheets and panels as the theme is */
/* Notification Center; 0: not from this copy (it needs its bundle) */
int  nx_mac_notify (const char *title, const char *body, const char *tab);
void nx_mac_unnotify (const char *tab);
void nx_mac_attention (void);				/* bounce the Dock icon, if we're not in front */
void nx_mac_choose_file (const char *title, const char *initial, int flags, nx_files_done done, void *ud);

/* desktop-mac.cpp, called by mac.m */
void nx_mac_quit (void);
void nx_mac_notification (const char *tab, const char *reply);	/* reply NULL: clicked */

/* mac.m; the menu bar, made again whenever it changes: begin, then for each
   menu open, its items and close, then end. keys is as the menu shows it
   ("⇧⌘G", "F1"). id is what nx_mac_menu_picked gets, or: */
enum
{
	NX_MAC_CLOSE = -1,		/* the window in front's own ⌘W */
	NX_MAC_ABOUT = 0,			/* in the app's menu, which begin makes */
	NX_MAC_PREFS = 1,
	NX_MAC_FIRST = 2
};
int nx_mac_menu_busy (void);				/* one is open: not now */
void nx_mac_menu_begin (void);
void nx_mac_menu_open (const char *title);
void nx_mac_menu_item (const char *label, const char *keys, int on, int enabled, int id);
void nx_mac_menu_separator (void);
void nx_mac_menu_close (void);
void nx_mac_menu_end (void);
/* macmenu.cpp, called by mac.m */
void nx_mac_menu_picked (int id);

/* desktop-mac.cpp, called by mac.m: each does its work as a message of the
   program, where the UI expects the core to change things */
void nx_mac_open_url (const char *url);	/* irc:// from another app */
void nx_mac_network_back (void);			/* woke up, or on another network */
void nx_mac_locked (int locked);			/* the screen locked, or we're back */
void nx_mac_file_chosen (nx_files_done done, void *ud, const char *path);	/* NULL: that's all */

#ifdef __cplusplus
}
#endif

#endif
