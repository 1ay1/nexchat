/* HexChat
 * Copyright (C) 1998-2010 Peter Zelezny.
 * Copyright (C) 2009-2013 Berke Viktor.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <time.h>
#include "hexchat.h"

#ifndef HEXCHAT_PROTO_H
#define HEXCHAT_PROTO_H

#define MESSAGE_TAGS_DATA_INIT			\
	{									\
		NULL, /* account name */		\
		FALSE, /* identified to nick */ \
		(time_t)0, /* timestamp */		\
		NULL, /* batch id */			\
		NULL, /* +typing */			\
		NULL, /* msgid */			\
		NULL, /* +draft/reply */		\
		FALSE, /* draft/multiline-concat */	\
		NULL, /* +draft/react */		\
		NULL, /* +draft/unreact */		\
		NULL, /* +draft/channel-context */	\
		FALSE, /* bot */			\
		NULL, /* label */			\
	}

#define STRIP_COLON(word, word_eol, idx) (word)[(idx)][0] == ':' ? (word_eol)[(idx)]+1 : (word)[(idx)]

/* Message tag information that might be passed along with a server message
 *
 * See http://ircv3.atheme.org/specification/capability-negotiation-3.1
 */
typedef struct 
{
	char *account;
	gboolean identified;
	time_t timestamp;
	char *batch;		/* the BATCH this line belongs to (IRCv3 batch) */
	char *typing;		/* +typing: active, paused or done */
	char *msgid;		/* the server's id for this message */
	char *reply;		/* +draft/reply: the msgid this one answers */
	gboolean concat;	/* draft/multiline-concat: joins the previous line without a newline */
	char *react;		/* +draft/react: what (an emoji) they put on the message in `reply` */
	char *unreact;		/* +draft/unreact: and took off it again */
	char *context;		/* +draft/channel-context: the channel a private line is about */
	gboolean bot;		/* bot: the sender says it's one */
	char *label;		/* label: the command of ours this answers (labeled-response) */
} message_tags_data;

void message_tags_data_free (message_tags_data *tags_data);
/* an IRCv3 server time as unix time; 0 if it doesn't parse */
time_t proto_parse_time (const char *s);

void proto_fill_her_up (server *serv);

#endif
