# x7-remoted (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11
PREFIX ?= /usr

PROGRAMS = x7-remoted

all: $(PROGRAMS)

x7-remoted: x7-remoted.c inject.c x7-remote.h inject.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ x7-remoted.c inject.c

install: $(PROGRAMS)
	install -D -m 0755 x7-remoted $(DESTDIR)$(PREFIX)/sbin/x7-remoted

clean:
	rm -f $(PROGRAMS)

.PHONY: all install clean
