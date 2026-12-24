/* What the server's history brings that is here already, and runs of joins
   and parts in a page that goes on top. */

#ifndef HEXCHAT_REPLAY_H
#define HEXCHAT_REPLAY_H

#include <time.h>
#include "hexchat.h"

/* a line was printed in sess (not on top) */
void replay_note (session *sess, const char *text, time_t stamp);
/* a message the history brings, said by nick at `when`: TRUE if it's shown
   here already (its msgid is known, or it's one of the lines of the second
   the page was asked from) */
gboolean replay_have (session *sess, const char *msgid, const char *nick, const char *text, time_t when);
void replay_forget (session *sess);

/* a join (kind 0), part (1) or quit (2) of nick in a page that goes on top:
   kept, to be said with the ones right after it as one line. The text event
   and its arguments are for when it stays alone */
void replay_older_coming (session *sess, int kind, const char *nick, int event,
								  const char *a, const char *b, const char *c, const char *d, time_t when);
/* something else goes on top, or the page is over: the run is printed */
void replay_older_flush (void);

#endif
