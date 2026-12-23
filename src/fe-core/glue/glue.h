/* What each UI provides to the shared glue, besides bridge.h's nx_ui_*. */
#ifndef NEXCHAT_GLUE_H
#define NEXCHAT_GLUE_H

#if defined NX_UI_GUI || defined NX_UI_TUI
#include "ui-names.h"	/* two UIs in one program: gen-ui.py */
#endif

/* something the UI shows changed: draw when the loop is next idle */
void ui_dirty (void);

/* first thing in fe_args: the macOS app points the libraries at its bundle.
   Returns the directory of the translations, or NULL for the installed one
   (g_free it). */
char *nx_fe_setup (void);

/* the command line is read; tui: --tui was given. Chooses the UI (../../nexchat/
   launch.c). Returns what fe_args does: -1 to start, else the exit status. */
extern int nx_ui_is_tui;
int nx_fe_args_done (int tui, int argc, char *argv[]);

#endif
