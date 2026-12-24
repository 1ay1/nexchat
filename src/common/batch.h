/* nexchat
 * Copyright (C) 2026 nexchat contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef NEXCHAT_BATCH_H
#define NEXCHAT_BATCH_H

/* BATCH +id type params / BATCH -id */
void batch_command (server *serv, char *word[], char *word_eol[]);
/* the same with the words apart (BATCH lines without a prefix) */
void batch_line (server *serv, const char *ref, const char *type, const char *param1, const char *params);
/* a QUIT/JOIN in a netsplit/netjoin batch: TRUE if it went into the
   summary printed when the batch ends */
gboolean batch_collect (server *serv, const char *id, session *sess, const char *nick);
/* forget open batches (disconnect) */
void batch_reset (server *serv);
/* the line belongs to a chathistory batch */
gboolean batch_is_history (server *serv, const char *id);
/* the tab whose command the batch id answers (labeled-response), or NULL */
session *batch_asker (server *serv, const char *id);
/* an answer came in the `metadata` batch id: its parameters, or NULL if id
   isn't one */
const char *batch_metadata_count (server *serv, const char *id);
/* the raw tags of the line being handled, for BATCH +id draft/multiline */
void batch_note_tags (const char *tags);
/* a PRIVMSG/NOTICE inside a draft/multiline batch: TRUE if it was kept
   (the whole message is replayed as plain lines when the batch ends) */
gboolean batch_multiline_take (server *serv, const char *id, const char *tags,
								const char *line, const message_tags_data *tags_data);

/* IRCv3 draft/chathistory: ask for the latest lines of a channel just
   joined (newer than what scrollback already shows) */
void chathistory_request (session *sess);
/* logged in: ask who wrote to us in private since we were last on this
   network (CHATHISTORY TARGETS); each gets its tab and what was said */
void chathistory_targets (server *serv);
/* one of them */
void chathistory_target (server *serv, const char *target);
/* we're on this network now (remembered for the next chathistory_targets) */
void chathistory_seen (server *serv);
/* scrolled to the top: what came before oldest (its time; 0 = the latest);
   FALSE if it can't be asked now */
gboolean chathistory_older (session *sess, time_t oldest);
/* the line with this batch id is from such a request (goes on top) */
gboolean batch_is_older (server *serv, const char *id);
/* the server refused a CHATHISTORY (target NULL: it didn't say whose) */
void chathistory_failed (server *serv, const char *target);
/* a message of a history batch about to be shown in sess (marks the start) */
void batch_history_count (server *serv, const char *id, session *sess, const char *msgid);
/* ...that is shown there already: counted as a line of the page, not shown */
void batch_history_repeat (server *serv, const char *id, session *sess, const char *msgid);
/* the window the history batch id is for, or NULL */
session *batch_history_session (server *serv, const char *id);
/* a line of it that isn't a message (draft/event-playback); shown: it's
   about to be printed in sess */
void batch_history_event (server *serv, const char *id, session *sess, const char *msgid,
								  time_t when, gboolean shown);

/* IRCv3 draft/read-marker: the server says target was read up to t (on
   another device, or what it remembers from before): clear its unread
   count when nothing newer has come in */
void readmarker_from_server (server *serv, const char *target, time_t t);
/* we looked at sess: tell the server it's read up to its newest line */
void readmarker_send (session *sess);
/* the same in a few seconds (a busy channel in front isn't one MARKREAD
   per line) */
void readmarker_soon (session *sess);

/* +typing (IRCv3 typing, behind gui_typing_show): nick in target says
   active/paused/done; the window shows who's typing */
void typing_from (server *serv, const char *nick, const char *target, const char *state);
/* what to show for sess ("alice is typing..."), or NULL; g_free it */
char *typing_text (session *sess);
/* drop typers gone stale (6 s / 30 s), saying they stopped */
void typing_expire (session *sess);
/* someone stopped being a typer by sending their line */
void typing_clear (session *sess, const char *nick);
/* we're typing in sess (gui_typing_send): tell the server, throttled;
   active FALSE when the line is sent or emptied */
void typing_send (session *sess, gboolean active);

/* +draft/reply (behind gui_replies): recent lines by msgid, so a reply
   can show what it answers */
void reply_remember (session *sess, const char *msgid, const char *nick, const char *text);
/* print "replying to alice: ..." above a line that replies to msgid */
void reply_show (session *sess, const char *msgid, time_t stamp);
/* the msgid of nick's last line here, or NULL */
const char *reply_last_from (session *sess, const char *nick);
/* who said msgid here and what ("nick\ttext"), or NULL */
const char *reply_lookup (session *sess, const char *msgid);
/* the n most recent lines here, newest first: a list of msgids (not
   copies; valid until more lines come). Caller frees the list only. */
GList *reply_recent (session *sess, int n);
/* send text as a reply to msgid (falls back to "nick: text" when the
   server can't carry it) */
void reply_send (session *sess, const char *msgid, const char *text);
/* forget everything for sess (closed) */
void reply_free (session *sess);
/* REDACT: msgid in target was deleted by nick, with reason or NULL */
void redact_from_server (server *serv, const char *nick, const char *target,
								 const char *msgid, const char *reason, time_t when);

/* may the client tag name ("typing", "draft/react": no +) be sent here?
   (cap message-tags, and not in ISUPPORT CLIENTTAGDENY) */
gboolean tag_allowed (server *serv, const char *name);

/* +draft/react (behind gui_reactions): nick put emoji on msgid in target,
   or (add FALSE) took it off */
void react_from (server *serv, const char *nick, const char *target, const char *msgid,
					  const char *emoji, gboolean add, time_t when);
/* nick has emoji on msgid here */
gboolean react_has (session *sess, const char *msgid, const char *emoji, const char *nick);
/* put emoji on msgid here (add FALSE: take ours off); says why if it can't */
void react_send (session *sess, const char *msgid, const char *emoji, gboolean add);
/* "+1", "heart", ":tada:" as the emoji they name; anything else as it is */
const char *react_emoji (const char *word);

#endif
