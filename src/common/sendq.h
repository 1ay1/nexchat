/* The send queue: what goes to the server, in which order, and how fast. */

#ifndef HEXCHAT_SENDQ_H
#define HEXCHAT_SENDQ_H

#include "hexchat.h"

/* a line (with its \r\n) for serv: sent now if the server will take it,
   kept and sent as soon as it will otherwise. Always 1 */
int sendq_add (server *serv, const char *buf, int len);
/* FALSE: the program is about to send, by itself, a command this server
   said it doesn't know. Not sent again on this connection */
gboolean sendq_wanted (server *serv, const char *line);
/* "421 <verb> :Unknown command" came. TRUE: the program had sent it by
   itself, so there's nothing to tell anyone (and it won't again) */
gboolean sendq_refused (server *serv, const char *verb);
/* a new connection: nothing is owed to the server yet */
void sendq_reset (server *serv);
/* what the user types is being handled (a command, a line): what it sends
   goes before what the program asks by itself. Returns what was set before */
gboolean sendq_typing (gboolean typing);

#endif
