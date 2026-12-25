/* The send queue: what goes to the server, in which order, and how fast. */

#ifndef HEXCHAT_SENDQ_H
#define HEXCHAT_SENDQ_H

#include "hexchat.h"

/* a line (with its \r\n) for serv: sent now if the server will take it,
   kept and sent as soon as it will otherwise. Always 1 */
int sendq_add (server *serv, const char *buf, int len);
/* a new connection: nothing is owed to the server yet */
void sendq_reset (server *serv);
/* what the user types is being handled (a command, a line): what it sends
   goes before what the program asks by itself. Returns what was set before */
gboolean sendq_typing (gboolean typing);

#endif
