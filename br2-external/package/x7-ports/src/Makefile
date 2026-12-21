# x7-tfdriver.so: TreeFrogUI's driver interface for the native ports
# cubevol: TreeFrogUI's button daemon, for the launcher scripts
# video_player: the stand-in for the sound player of TreeFrogUI's cubegm
# keymap.txt: TreeFrogUI's button map for the cards (ports read it before
#              their own defaults)
# (built by Buildroot with the target toolchain; tests/ports builds them too)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -std=gnu11 -fPIC -fvisibility=hidden
PREFIX ?= /usr

all: x7-tfdriver.so cubevol

# libdl: dlopen of libasound (part of libc since glibc 2.34; harmless before)
x7-tfdriver.so: x7-tfdriver.c x7-joykey.h
	$(CC) $(CFLAGS) $(LDFLAGS) -shared -Wl,-soname,x7-tfdriver.so -Wl,-z,defs \
		-o $@ x7-tfdriver.c -lpthread -ldl

cubevol: cubevol.c x7-joykey.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ cubevol.c -lpthread

install: all
	install -D -m 0755 x7-tfdriver.so $(DESTDIR)$(PREFIX)/lib/x7-tfdriver.so
	install -D -m 0755 cubevol $(DESTDIR)$(PREFIX)/bin/cubevol
	install -D -m 0755 video_player $(DESTDIR)$(PREFIX)/share/x7game/tf/video_player
	install -D -m 0644 keymap.txt $(DESTDIR)$(PREFIX)/share/x7game/tf/keymap.txt

clean:
	rm -f x7-tfdriver.so cubevol

.PHONY: all install clean