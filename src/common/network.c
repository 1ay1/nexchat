/* X-Chat
 * Copyright (C) 2001 Peter Zelezny.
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

/* ipv4 and ipv6 networking functions with a common interface */

#include "config.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <glib.h>

#ifndef WIN32
#include <unistd.h>
#endif

#define WANTSOCKET
#define WANTARPA
#define WANTDNS
#include "inet.h"

#ifndef WIN32
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <netinet/tcp.h>
#endif

#define NETWORK_PRIVATE
#include "network.h"

#define RAND_INT(n) ((int)(rand() / (RAND_MAX + 1.0) * (n)))


/* ================== COMMON ================= */

static void
net_set_socket_options (int sok)
{
	socklen_t sw;

	sw = 1;
	setsockopt (sok, SOL_SOCKET, SO_REUSEADDR, (char *) &sw, sizeof (sw));
	sw = 1;
	setsockopt (sok, SOL_SOCKET, SO_KEEPALIVE, (char *) &sw, sizeof (sw));
	/* a line goes out at once, not when the one before has been acknowledged */
	sw = 1;
	setsockopt (sok, IPPROTO_TCP, TCP_NODELAY, (char *) &sw, sizeof (sw));
}

char *
net_ip (guint32 addr)
{
	struct in_addr ia;

	ia.s_addr = htonl (addr);
	return inet_ntoa (ia);
}

void
net_store_destroy (netstore * ns)
{
	if (ns->ip6_hostent)
		freeaddrinfo (ns->ip6_hostent);
	g_free (ns);
}

netstore *
net_store_new (void)
{
	return g_new0 (netstore, 1);
}

/* =================== IPV6 ================== */

char *
net_resolve (netstore * ns, char *hostname, int port, char **real_host)
{
	struct addrinfo hints;
	char ipstring[MAX_HOSTNAME];
	char portstring[MAX_HOSTNAME];
	int ret;

/*	if (ns->ip6_hostent)
		freeaddrinfo (ns->ip6_hostent);*/

	sprintf (portstring, "%d", port);

	memset (&hints, 0, sizeof (struct addrinfo));
	hints.ai_family = PF_UNSPEC; /* support ipv6 and ipv4 */
	hints.ai_flags = AI_CANONNAME | AI_ADDRCONFIG;
	hints.ai_socktype = SOCK_STREAM;

	if (port == 0)
		ret = getaddrinfo (hostname, NULL, &hints, &ns->ip6_hostent);
	else
		ret = getaddrinfo (hostname, portstring, &hints, &ns->ip6_hostent);
	if (ret != 0)
		return NULL;

#ifdef LOOKUPD	/* See note about lookupd above the IPv4 version of net_resolve. */
	struct addrinfo *tmp;
	int count = 0;

	for (tmp = ns->ip6_hostent; tmp; tmp = tmp->ai_next)
		count ++;

	count = RAND_INT(count);
	
	while (count--) ns->ip6_hostent = ns->ip6_hostent->ai_next;
#endif

	/* find the numeric IP number */
	ipstring[0] = 0;
	getnameinfo (ns->ip6_hostent->ai_addr, ns->ip6_hostent->ai_addrlen,
					 ipstring, sizeof (ipstring), NULL, 0, NI_NUMERICHOST);

	if (ns->ip6_hostent->ai_canonname)
		*real_host = g_strdup (ns->ip6_hostent->ai_canonname);
	else
		*real_host = g_strdup (hostname);

	return g_strdup (ipstring);
}

/* the only thing making this interface unclean, this shitty sok4, sok6 business */

#ifdef WIN32

int
net_connect (netstore * ns, int sok4, int sok6, int *sok_return)
{
	struct addrinfo *res;
	int error = -1;

	for (res = ns->ip6_hostent; res; res = res->ai_next)
	{
		switch (res->ai_family)
		{
		case AF_INET:
			error = connect (sok4, res->ai_addr, res->ai_addrlen);
			*sok_return = sok4;
			break;
		case AF_INET6:
			error = connect (sok6, res->ai_addr, res->ai_addrlen);
			*sok_return = sok6;
			break;
		default:
			error = 1;
		}

		if (error == 0)
			break;
	}

	return error;
}

#else

#define TRIES 16
#define HEADSTART 250		/* ms an address has before the next is tried too (RFC 8305) */
#define GIVE_UP 60000

/* A socket for one more address: a socket whose connect() failed can't be
   used again (macOS: "already connected"). Bound as the first one is. */
static int
another_socket (int like, int family)
{
	struct sockaddr_storage a;
	socklen_t len = sizeof (a);
	int s = socket (family, SOCK_STREAM, IPPROTO_TCP);

	if (s == -1)
		return -1;
	net_set_socket_options (s);
	if (!getsockname (like, (struct sockaddr *) &a, &len) && a.ss_family == family)
	{
		if (family == AF_INET)
			((struct sockaddr_in *) &a)->sin_port = 0;
		else
			((struct sockaddr_in6 *) &a)->sin6_port = 0;
		bind (s, (struct sockaddr *) &a, len);
	}
	return s;
}

/* The host's addresses in turn, the next one also when the last hasn't
   answered for a quarter of a second: an IPv6 that goes nowhere costs that, not the
   minute and more of a connect() that waits. Uses sok4 and sok6 first; any
   other socket in *sok_return is one it made. */
int
net_connect (netstore * ns, int sok4, int sok6, int *sok_return)
{
	struct addrinfo *res = ns->ip6_hostent;
	struct pollfd p[TRIES];
	gboolean used4 = FALSE, used6 = FALSE;
	int n = 0, open = 0, i, err = 0, won = -1;
	const gint64 end = g_get_monotonic_time () + GIVE_UP * (gint64) 1000;

	while (won == -1)
	{
		gint64 left = (end - g_get_monotonic_time ()) / 1000;

		if (left <= 0)
		{
			err = ETIMEDOUT;
			break;
		}
		if (res && n < TRIES)
		{
			gboolean v6 = res->ai_family == AF_INET6;
			int sok = -1;

			if (v6 || res->ai_family == AF_INET)
			{
				gboolean *used = v6 ? &used6 : &used4;
				int first = v6 ? sok6 : sok4;
				sok = *used ? another_socket (first, res->ai_family) : first;
				*used = TRUE;
			}
			if (sok != -1)
			{
				set_nonblocking (sok);
				if (!connect (sok, res->ai_addr, res->ai_addrlen))
					won = sok;
				else if (errno == EINPROGRESS || errno == EINTR)
				{
					p[n].fd = sok;
					p[n].events = POLLOUT;
					p[n].revents = 0;
					n++;
					open++;
				}
				else
					err = errno;
			}
			res = res->ai_next;
			if (won != -1)
				break;
			if (!open)
				continue;
			left = MIN (left, HEADSTART);
		}
		else if (!open)
			break;

		if (poll (p, n, left) < 1)
			continue;
		for (i = 0; i < n && won == -1; i++)
		{
			int e = 0;
			socklen_t len = sizeof (e);

			if (p[i].fd == -1 || !p[i].revents)
				continue;
			if (getsockopt (p[i].fd, SOL_SOCKET, SO_ERROR, &e, &len))
				e = errno;
			if (!e)
				won = p[i].fd;
			else
			{
				err = e;
				p[i].fd = -1;	/* poll() skips it */
				open--;
			}
		}
	}

	/* the child ends soon, and its sockets with it: only the parent's are left */
	if (won == -1)
	{
		errno = err ? err : ECONNREFUSED;
		return -1;
	}
	set_blocking (won);
	*sok_return = won;
	return 0;
}

/* a socket to another process, over a socketpair() */
int
net_send_fd (int via, int fd)
{
	char byte = 0, room[CMSG_SPACE (sizeof (int))];
	struct iovec io = { &byte, 1 };
	struct msghdr m;
	struct cmsghdr *c;

	memset (&m, 0, sizeof (m));
	memset (room, 0, sizeof (room));
	m.msg_iov = &io;
	m.msg_iovlen = 1;
	m.msg_control = room;
	m.msg_controllen = sizeof (room);
	c = CMSG_FIRSTHDR (&m);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN (sizeof (int));
	memcpy (CMSG_DATA (c), &fd, sizeof (int));
	return sendmsg (via, &m, 0) == 1;
}

int
net_recv_fd (int via)
{
	char byte, room[CMSG_SPACE (sizeof (int))];
	struct iovec io = { &byte, 1 };
	struct msghdr m;
	struct cmsghdr *c;
	int fd = -1;

	memset (&m, 0, sizeof (m));
	m.msg_iov = &io;
	m.msg_iovlen = 1;
	m.msg_control = room;
	m.msg_controllen = sizeof (room);
	if (recvmsg (via, &m, 0) == 1 && (c = CMSG_FIRSTHDR (&m)) && c->cmsg_type == SCM_RIGHTS)
		memcpy (&fd, CMSG_DATA (c), sizeof (int));
	return fd;
}

#endif

void
net_bind (netstore * tobindto, int sok4, int sok6)
{
	bind (sok4, tobindto->ip6_hostent->ai_addr,
			tobindto->ip6_hostent->ai_addrlen);
	bind (sok6, tobindto->ip6_hostent->ai_addr,
			tobindto->ip6_hostent->ai_addrlen);
}

void
net_sockets (int *sok4, int *sok6)
{
	*sok4 = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	*sok6 = socket (AF_INET6, SOCK_STREAM, IPPROTO_TCP);
	net_set_socket_options (*sok4);
	net_set_socket_options (*sok6);
}

void
udp_sockets (int *sok4, int *sok6)
{
	*sok4 = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	*sok6 = socket (AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
}
