# x7-sandbox and x7-portcfg (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -std=gnu11
PREFIX ?= /usr

PROGRAMS = x7-sandbox x7-portcfg

all: $(PROGRAMS)

# the path walk and the launcher scripts' id rule both share: a change of
# either rebuilds both
$(PROGRAMS): x7-walk.h x7-script.h

%: %.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

install: $(PROGRAMS)
	install -D -m 0755 x7-sandbox $(DESTDIR)$(PREFIX)/bin/x7-sandbox
	install -D -m 0755 x7-portcfg $(DESTDIR)$(PREFIX)/bin/x7-portcfg

clean:
	rm -f $(PROGRAMS)

.PHONY: all install clean
