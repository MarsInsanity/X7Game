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
	slide.c wlist.c nav.c setpages.c about.c legal.c radio.c widgetdemo.c \
	theme.c motion.c sysclock.c display.c frametime.c themecards.c \
	dispage.c syspage.c clockpick.c reset.c bootfile.c
OBJS = $(SOURCES:.c=.o)
HEADERS = app.h main.h ui.h frame.h scenes.h search.h options.h launch.h \
	games.h gamelist.h labels.h settings.h kbd.h fb.h input.h gfx.h r3d.h \
	scene.h colors.h tint.h ingame.h setmodel.h font_roboto.h icons.h \
	icons_data.h sysconf.h sysinfo.h slide.h wlist.h nav.h setpages.h \
	about.h legal.h radio.h widgetdemo.h theme.h motion.h sysclock.h \
	display.h frametime.h themecards.h dispage.h syspage.h clockpick.h \
	reset.h bootfile.h

all: $(PROGRAM)

$(PROGRAM): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) -lm

# header dependencies (every header a file includes, and the ones
# those include)
main.o: main.c app.h fb.h frame.h frametime.h games.h gfx.h input.h \
	launch.h main.h nav.h options.h r3d.h scene.h scenes.h search.h \
	settings.h theme.h ui.h wlist.h
ui.o: ui.c app.h frametime.h games.h gfx.h main.h nav.h options.h \
	scene.h search.h sysclock.h theme.h ui.h wlist.h
frame.o: frame.c app.h fb.h frame.h frametime.h games.h gfx.h input.h \
	kbd.h main.h motion.h nav.h options.h r3d.h scene.h scenes.h \
	sysclock.h theme.h ui.h wlist.h
scenes.o: scenes.c app.h colors.h games.h gfx.h motion.h r3d.h scene.h \
	scenes.h theme.h
search.o: search.c app.h fb.h frame.h games.h gfx.h input.h kbd.h \
	main.h scene.h search.h theme.h ui.h
options.o: options.c app.h colors.h games.h gfx.h input.h options.h \
	scene.h search.h settings.h theme.h ui.h
launch.o: launch.c app.h fb.h frame.h games.h gfx.h ingame.h input.h \
	launch.h main.h motion.h r3d.h scene.h scenes.h settings.h slide.h \
	theme.h ui.h
games.o: games.c gamelist.h games.h labels.h scene.h
gamelist.o: gamelist.c gamelist.h games.h scene.h
labels.o: labels.c games.h labels.h scene.h tint.h
settings.o: settings.c games.h scene.h settings.h
kbd.o: kbd.c gfx.h input.h kbd.h theme.h
fb.o: fb.c fb.h games.h gfx.h scene.h
input.o: input.c games.h input.h scene.h
gfx.o: gfx.c font_roboto.h gfx.h
r3d.o: r3d.c gfx.h r3d.h scene.h tint.h
scene.o: scene.c scene.h
colors.o: colors.c colors.h games.h labels.h scene.h settings.h tint.h
tint.o: tint.c scene.h tint.h
ingame.o: ingame.c app.h display.h fb.h games.h gfx.h ingame.h input.h \
	main.h scene.h theme.h
setmodel.o: setmodel.c scene.h setmodel.h
icons.o: icons.c gfx.h icons.h icons_data.h
sysconf.o: sysconf.c games.h scene.h sysconf.h
sysinfo.o: sysinfo.c games.h main.h scene.h sysinfo.h
slide.o: slide.c app.h games.h gfx.h motion.h scene.h slide.h theme.h
wlist.o: wlist.c app.h games.h gfx.h icons.h input.h scene.h theme.h \
	themecards.h wlist.h
nav.o: nav.c app.h frame.h frametime.h games.h gfx.h icons.h input.h \
	main.h motion.h nav.h scene.h setpages.h slide.h sysconf.h theme.h \
	ui.h wlist.h
setpages.o: setpages.c about.h dispage.h icons.h nav.h setpages.h \
	sysconf.h sysinfo.h syspage.h wlist.h
about.o: about.c about.h app.h games.h gfx.h input.h kbd.h legal.h \
	nav.h scene.h sysconf.h sysinfo.h theme.h ui.h wlist.h
legal.o: legal.c app.h games.h gfx.h input.h legal.h nav.h scene.h \
	theme.h wlist.h
radio.o: radio.c nav.h radio.h wlist.h
widgetdemo.o: widgetdemo.c icons.h nav.h radio.h widgetdemo.h wlist.h
theme.o: theme.c app.h bootfile.h frame.h games.h gfx.h scene.h \
	slide.h sysconf.h theme.h
motion.o: motion.c motion.h sysconf.h
sysclock.o: sysclock.c bootfile.h main.h sysclock.h sysconf.h
display.o: display.c display.h games.h main.h scene.h
frametime.o: frametime.c app.h frametime.h games.h gfx.h main.h \
	scene.h sysconf.h theme.h
themecards.o: themecards.c app.h games.h gfx.h icons.h scene.h theme.h \
	themecards.h
dispage.o: dispage.c dispage.h display.h icons.h motion.h nav.h \
	radio.h sysconf.h theme.h ui.h wlist.h
syspage.o: syspage.c clockpick.h frametime.h nav.h reset.h sysclock.h \
	sysconf.h syspage.h ui.h widgetdemo.h wlist.h
clockpick.o: clockpick.c app.h clockpick.h games.h gfx.h input.h nav.h \
	scene.h sysclock.h theme.h ui.h wlist.h
reset.o: reset.c app.h colors.h display.h frametime.h games.h gfx.h \
	input.h motion.h nav.h reset.h scene.h settings.h sysconf.h theme.h \
	ui.h wlist.h
bootfile.o: bootfile.c bootfile.h games.h scene.h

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
