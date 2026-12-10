# x7-sandbox (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -std=gnu11
PREFIX ?= /usr

PROGRAMS = x7-sandbox

all: $(PROGRAMS)

%: %.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

install: $(PROGRAMS)
	install -D -m 0755 x7-sandbox $(DESTDIR)$(PREFIX)/bin/x7-sandbox

clean:
	rm -f $(PROGRAMS)

.PHONY: all install clean
