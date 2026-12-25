/* draft/metadata-2 (IRCv3): what people and channels say about themselves:
   a display name, an avatar, pronouns, a status, a homepage. */

#ifndef HEXCHAT_METADATA_H
#define HEXCHAT_METADATA_H

#include "hexchat.h"

/* we're in (or the capability came later): say which keys we want to hear
   about, and set ours (irc_display_name, irc_avatar) */
void metadata_subscribe (server *serv);
/* the capability's value in CAP LS ("before-connect,max-subs=50,max-keys=25") */
void metadata_cap_value (server *serv, const char *value);
/* "METADATA: Unknown command": the capability was offered and the command
   isn't there (a bouncer in front of a network without it). Nothing more is
   sent on this connection. say_in: where to say so (someone typed it), or NULL */
void metadata_unknown (server *serv, session *say_in);
/* RPL_METADATASUBOK for this many keys */
void metadata_subscribed (server *serv, int keys);
/* FAIL METADATA <code> <key>: TRUE if it's the server turning down a key of
   our own subscription (nothing to tell anyone) */
gboolean metadata_fail_quiet (server *serv, const char *code, const char *key);
/* target's key is value now (NULL or "": it has none). "*" is us */
void metadata_store (server *serv, const char *target, const char *key, const char *value);
/* ...as an answer (RPL_KEYVALUE, RPL_KEYNOTSET): said too, when it's to
   something typed. batched: it came in a `metadata` batch, whose parameters
   are batch_params. to_us: the numeric names us as its receiver (Ergo tells
   of other people's changes with one that names nobody) */
void metadata_answer (server *serv, const char *target, const char *key, const char *value, time_t stamp,
							 gboolean batched, const char *batch_params, gboolean to_us);
/* what the server keeps under key for target, or NULL */
const char *metadata_get (server *serv, const char *target, const char *key);
/* target's display name fit for a list (no codes, not endless), or NULL if
   it has none or it's just its nick. Free it */
char *metadata_display (server *serv, const char *nick);
void metadata_renamed (server *serv, const char *from, const char *to);
/* nick joined a channel we're in: what it has set is asked for */
void metadata_joined (server *serv, const char *nick);
/* nick is nowhere we can see any more */
void metadata_gone (server *serv, const char *nick);
/* RPL_METADATASYNCLATER: ask again for target's in secs seconds */
void metadata_sync_later (server *serv, const char *target, int secs);
/* a `metadata` batch ended having brought n answers about target */
void metadata_batch_end (server *serv, session *asker, const char *target, int n);
void metadata_reset (server *serv);
/* /metadata, /displayname, /avatar: FALSE to show the command's help */
int metadata_command (session *sess, char *word[], char *word_eol[]);
int metadata_set_own (session *sess, const char *key, const char *value);

#endif
