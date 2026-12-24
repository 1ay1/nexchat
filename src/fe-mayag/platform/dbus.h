/* The Linux desktop, asked over D-Bus (dbus.c): notifications, the file
 * chooser and dark mode. Each says 0 where the desktop has no such service. */
#ifndef NEXCHAT_GUI_DBUS_H
#define NEXCHAT_GUI_DBUS_H

#include "bridge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 is dark; asked once, and told when it changes */
int  nx_dbus_dark (void);
/* tab ("network\tchannel", or NULL): a click on it goes there, and it's
   taken down by nx_dbus_unnotify once that's been read */
int  nx_dbus_notify (const char *title, const char *body, const char *tab);
void nx_dbus_unnotify (const char *tab);
/* the portal's chooser: done gets each path, then NULL */
int  nx_dbus_choose_file (const char *title, const char *initial, int flags, nx_files_done done, void *ud);

#ifdef __cplusplus
}
#endif
#endif
