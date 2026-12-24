/* labeled-response (IRCv3): what the server answers to a command is shown in
   the tab the command was typed in. */

#ifndef HEXCHAT_LABEL_H
#define HEXCHAT_LABEL_H

#include "hexchat.h"

/* the tab whose command is being run (handle_command); NULL: none. What it
   sends is labelled. Returns what was set before, to put back after */
session *label_asking (session *sess);
/* the line about to go to serv, with a label in front if it's an answer we'd
   want back in the asking tab; NULL: sent as it is. *len is the new length */
char *label_line (server *serv, const char *buf, int *len);
/* an answer with this label came: the tab that asked, if it's still there */
session *label_take (server *serv, const char *label);
/* where a line for sess goes: the asking tab instead of the server's, while
   an answer to it is being handled */
session *label_redirect (session *sess);
void label_reset (server *serv);

#endif
