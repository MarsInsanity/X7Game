# x7-frontend (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11 -O2 -ffast-math
PREFIX ?= /usr

PROGRAM = x7-frontend
SOURCES = main.c fb.c input.c gfx.c r3d.c scene.c games.c settings.c kbd.c
OBJS = $(SOURCES:.c=.o)
HEADERS = fb.h input.h gfx.h r3d.h scene.h games.h settings.h kbd.h font_roboto.h

all: $(PROGRAM)

$(PROGRAM): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) -lm

# header dependencies
main.o: main.c fb.h input.h gfx.h r3d.h scene.h games.h settings.h kbd.h
fb.o: fb.c fb.h gfx.h
input.o: input.c input.h
gfx.o: gfx.c gfx.h font_roboto.h
r3d.o: r3d.c r3d.h scene.h gfx.h
scene.o: scene.c scene.h
games.o: games.c games.h scene.h
settings.o: settings.c settings.h games.h
kbd.o: kbd.c kbd.h gfx.h input.h

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# a test build for the PC: headless (no framebuffer, snapshots to files, a
# virtual clock and a script instead of the pad), see the frontend spec
HOSTCC ?= cc
HOSTFLAGS = -O2 -g -DX7_HEADLESS -std=gnu11 -Wall -Wextra -Wno-unused-parameter

host: $(SOURCES) $(HEADERS)
	$(HOSTCC) $(HOSTFLAGS) -o x7-frontend-host $(SOURCES) -lm

install: $(PROGRAM)
	install -D -m 0755 x7-frontend $(DESTDIR)$(PREFIX)/bin/x7-frontend

clean:
	rm -f $(PROGRAM) x7-frontend-host $(OBJS)

.PHONY: all host install clean