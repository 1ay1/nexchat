/* What you said and the server doesn't have yet: for the UIs to show. */
#ifndef HEXCHAT_SENDING_H
#define HEXCHAT_SENDING_H

#include "hexchat.h"

/* with echo-message, a line is shown when it comes back: until then it's here */
void sending_add (server *serv, const char *target, const char *text);
void sending_echoed (session *sess, const char *text);
void sending_refused (server *serv, const char *target);	/* 404 and the like */
/* the connection is over: says what never arrived */
void sending_lost (server *serv);
void sending_free (session *sess);

int sending_count (session *sess);
const char *sending_text (session *sess, int i);	/* oldest first */
/* lines held back so the server doesn't throw us off for flooding, or that the
   connection had no room for yet */
int sending_queued (session *sess);
/* don't send those; returns how many there were */
int sending_stop (session *sess);

#endif
