// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * x7nc - a stand-in for the two BusyBox applets x7-bench's file transfer
 * uses, for machines whose BusyBox has no "nc -s" (the console's is built
 * with NC_110_COMPAT; Ubuntu's busybox package is not). Installed under the
 * names it is called by (tests/bench/run-tests.sh links it as nc and
 * netstat):
 *
 *   nc -l -s ADDR -p PORT   accept one connection on ADDR:PORT, then copy
 *                           stdin to it and it to stdout until it closes
 *   nc HOST PORT            connect and do the same
 *   netstat -ltn            the listening TCP sockets, in BusyBox's layout
 *
 * Like BusyBox's, it keeps reading the connection after stdin ends (the
 * sender half-closes), and leaves when the peer closes or stdout is gone.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int netstat_main(void)
{
	FILE *f = fopen("/proc/net/tcp", "r");
	char line[512];

	if (!f)
		return 1;
	if (!fgets(line, sizeof(line), f))
		return 1;
	while (fgets(line, sizeof(line), f)) {
		unsigned ip, port, st;
		char *p = strchr(line, ':');

		if (!p || sscanf(p + 1, " %x:%x %*x:%*x %x", &ip, &port, &st) != 3)
			continue;
		if (st != 0x0a)
			continue;
		printf("tcp        0      0 %u.%u.%u.%u:%u          0.0.0.0:*               LISTEN\n",
		       ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24, port);
	}
	fclose(f);
	return 0;
}

static int copy_loop(int s)
{
	struct pollfd p[2];
	char buf[65536];
	int in_open = 1, sock_open = 1;

	/* each direction ends by itself: the peer's half-close does not stop
	 * what is still being sent, and the end of stdin does not stop what
	 * is still arriving; done when both have ended */
	while (in_open || sock_open) {
		ssize_t n;

		p[0].fd = in_open ? 0 : -1;
		p[0].events = POLLIN;
		p[1].fd = sock_open ? s : -1;
		p[1].events = POLLIN;
		if (poll(p, 2, -1) < 0) {
			if (errno == EINTR)
				continue;
			return 1;
		}
		if (sock_open && (p[1].revents & (POLLIN | POLLHUP | POLLERR))) {
			n = read(s, buf, sizeof(buf));
			if (n <= 0) {
				sock_open = 0;
				continue;
			}
			for (ssize_t o = 0; o < n;) {
				ssize_t w = write(1, buf + o, (size_t)(n - o));

				if (w <= 0)
					return 1;
				o += w;
			}
		}
		if (in_open && (p[0].revents & (POLLIN | POLLHUP))) {
			n = read(0, buf, sizeof(buf));
			if (n <= 0) {
				shutdown(s, SHUT_WR);
				in_open = 0;
			} else {
				for (ssize_t o = 0; o < n;) {
					ssize_t w = write(s, buf + o, (size_t)(n - o));

					if (w <= 0)
						return 0;
					o += w;
				}
			}
		}
	}
	return 0;
}

int main(int argc, char **argv)
{
	const char *me = strrchr(argv[0], '/');
	const char *addr = "0.0.0.0", *host = NULL, *port = NULL;
	int listen_mode = 0, i, s, one = 1;
	struct sockaddr_in sa;

	me = me ? me + 1 : argv[0];
	if (!strcmp(me, "netstat"))
		return netstat_main();
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-l"))
			listen_mode = 1;
		else if (!strcmp(argv[i], "-s") && i + 1 < argc)
			addr = argv[++i];
		else if (!strcmp(argv[i], "-p") && i + 1 < argc)
			port = argv[++i];
		else if (!host && !listen_mode)
			host = argv[i];
		else if (!port)
			port = argv[i];
	}
	if (!port) {
		fprintf(stderr, "x7nc: no port\n");
		return 1;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons((unsigned short)atoi(port));
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0)
		return 1;
	if (listen_mode) {
		int c;

		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		if (inet_pton(AF_INET, addr, &sa.sin_addr) != 1 ||
		    bind(s, (struct sockaddr *)&sa, sizeof(sa)) || listen(s, 1)) {
			perror("x7nc: listen");
			return 1;
		}
		c = accept(s, NULL, NULL);
		if (c < 0)
			return 1;
		close(s);
		s = c;
	} else {
		if (!host || inet_pton(AF_INET, host, &sa.sin_addr) != 1 ||
		    connect(s, (struct sockaddr *)&sa, sizeof(sa))) {
			perror("x7nc: connect");
			return 1;
		}
	}
	return copy_loop(s);
}
