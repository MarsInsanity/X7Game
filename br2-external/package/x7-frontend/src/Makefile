# x7-frontend (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11 -O2 -ffast-math
PREFIX ?= /usr

PROGRAM = x7-frontend
SOURCES = main.c ui.c frame.c scenes.c search.c options.c launch.c \
	games.c gamelist.c labels.c settings.c kbd.c fb.c input.c gfx.c r3d.c \
	scene.c colors.c tint.c ingame.c setmodel.c icons.c sysconf.c sysinfo.c \
	slide.c wlist.c nav.c setpages.c about.c legal.c radio.c widgetdemo.c
OBJS = $(SOURCES:.c=.o)
HEADERS = app.h main.h ui.h frame.h scenes.h search.h options.h launch.h \
	games.h gamelist.h labels.h settings.h kbd.h fb.h input.h gfx.h r3d.h \
	scene.h colors.h tint.h ingame.h setmodel.h font_roboto.h icons.h \
	icons_data.h sysconf.h sysinfo.h slide.h wlist.h nav.h setpages.h \
	about.h legal.h radio.h widgetdemo.h

all: $(PROGRAM)

$(PROGRAM): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) -lm

# header dependencies
main.o: main.c app.h fb.h frame.h games.h gfx.h input.h launch.h main.h \
	nav.h options.h r3d.h scene.h scenes.h search.h settings.h ui.h wlist.h
ui.o: ui.c app.h games.h gfx.h main.h nav.h options.h scene.h search.h ui.h \
	wlist.h
frame.o: frame.c app.h fb.h frame.h games.h gfx.h input.h kbd.h main.h \
	nav.h options.h r3d.h scene.h scenes.h ui.h wlist.h
scenes.o: scenes.c app.h colors.h games.h gfx.h r3d.h scene.h scenes.h
search.o: search.c app.h fb.h frame.h games.h gfx.h input.h kbd.h main.h \
	scene.h search.h ui.h
options.o: options.c app.h colors.h games.h gfx.h input.h options.h scene.h \
	search.h settings.h ui.h
launch.o: launch.c app.h fb.h frame.h games.h gfx.h ingame.h input.h \
	launch.h main.h r3d.h scene.h settings.h slide.h ui.h
ingame.o: ingame.c app.h fb.h games.h gfx.h ingame.h input.h main.h scene.h
games.o: games.c games.h gamelist.h labels.h scene.h
gamelist.o: gamelist.c gamelist.h games.h scene.h
labels.o: labels.c games.h labels.h scene.h tint.h
settings.o: settings.c games.h scene.h settings.h
kbd.o: kbd.c gfx.h input.h kbd.h
fb.o: fb.c fb.h games.h gfx.h scene.h
input.o: input.c input.h
gfx.o: gfx.c gfx.h font_roboto.h
r3d.o: r3d.c gfx.h r3d.h scene.h tint.h
scene.o: scene.c scene.h
setmodel.o: setmodel.c setmodel.h scene.h
colors.o: colors.c colors.h games.h labels.h scene.h settings.h tint.h
tint.o: tint.c scene.h tint.h
icons.o: icons.c icons.h icons_data.h gfx.h
sysconf.o: sysconf.c games.h scene.h sysconf.h
sysinfo.o: sysinfo.c games.h main.h scene.h sysinfo.h
slide.o: slide.c app.h games.h gfx.h scene.h slide.h
wlist.o: wlist.c app.h gfx.h icons.h input.h wlist.h games.h scene.h
nav.o: nav.c app.h frame.h gfx.h icons.h input.h main.h nav.h setpages.h \
	slide.h sysconf.h ui.h wlist.h games.h scene.h
setpages.o: setpages.c about.h icons.h nav.h setpages.h sysconf.h \
	sysinfo.h widgetdemo.h wlist.h
about.o: about.c about.h app.h gfx.h input.h kbd.h legal.h nav.h sysconf.h \
	sysinfo.h ui.h wlist.h games.h scene.h
legal.o: legal.c app.h games.h gfx.h input.h legal.h nav.h wlist.h scene.h
radio.o: radio.c nav.h radio.h wlist.h
widgetdemo.o: widgetdemo.c icons.h nav.h radio.h widgetdemo.h wlist.h

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# a test build for the PC: headless (no framebuffer, snapshots to files, a
# virtual clock and a script instead of the pad; see X7FE_SCRIPT in
# input.c and main.c)
HOSTCC ?= cc
HOSTFLAGS = -O2 -g -DX7_HEADLESS -std=gnu11 -Wall -Wextra -Wno-unused-parameter

host: $(SOURCES) $(HEADERS)
	$(HOSTCC) $(HOSTFLAGS) -o x7-frontend-host $(SOURCES) -lm

install: $(PROGRAM)
	install -D -m 0755 x7-frontend $(DESTDIR)$(PREFIX)/bin/x7-frontend

clean:
	rm -f $(PROGRAM) x7-frontend-host $(OBJS)

.PHONY: all host install clean
