# x7-frontend (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11 -O2 -ffast-math
PREFIX ?= /usr

PROGRAM = x7-frontend
SOURCES = main.c ui.c frame.c scenes.c search.c options.c launch.c \
	games.c gamelist.c gmeta.c labels.c settings.c kbd.c fb.c input.c gfx.c r3d.c \
	scene.c colors.c tint.c ingame.c setmodel.c icons.c sysconf.c sysinfo.c \
	slide.c wlist.c nav.c setpages.c about.c legal.c radio.c widgetdemo.c \
	theme.c motion.c sysclock.c display.c frametime.c themecards.c \
	dispage.c syspage.c clockpick.c reset.c bootfile.c toast.c custpage.c \
	stars.c ginfo.c layer.c overlay.c battery.c apps.c ease.c ripple.c \
	lift.c i18n.c cjkfont.c storscan.c shelf.c storage.c egg.c sfx.c
OBJS = $(SOURCES:.c=.o)
HEADERS = app.h main.h ui.h frame.h scenes.h search.h options.h launch.h \
	games.h gamelist.h gmeta.h labels.h settings.h kbd.h fb.h input.h gfx.h r3d.h \
	scene.h colors.h tint.h ingame.h setmodel.h font_roboto.h icons.h \
	icons_data.h sysconf.h sysinfo.h slide.h wlist.h nav.h setpages.h \
	about.h legal.h radio.h widgetdemo.h theme.h motion.h sysclock.h \
	display.h frametime.h themecards.h dispage.h syspage.h clockpick.h \
	reset.h bootfile.h toast.h blend.h custpage.h \
	stars.h ginfo.h layer.h overlay.h battery.h apps.h ease.h ripple.h \
	lift.h i18n.h cjkfont.h i18n_data.h storscan.h shelf.h storage.h \
	egg.h sfx.h

# the translation tables, made from the TSV files (tools/i18n/gen.py; the
# Buildroot package passes the two paths, these are the source tree's)
I18N_DIR ?= ../../../../assets/i18n
I18N_GEN ?= ../../../../tools/i18n/gen.py
I18N_TSV = $(wildcard $(I18N_DIR)/*.tsv)

all: $(PROGRAM)

$(PROGRAM): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) -lm

# header dependencies (every header a file includes, and the ones
# those include)
main.o: main.c app.h cjkfont.h ease.h fb.h frame.h frametime.h games.h \
	gfx.h ginfo.h gmeta.h i18n.h input.h launch.h lift.h main.h nav.h \
	options.h overlay.h r3d.h ripple.h scene.h scenes.h search.h \
	settings.h theme.h toast.h ui.h wlist.h
ui.o: ui.c app.h battery.h ease.h frametime.h games.h gfx.h ginfo.h \
	gmeta.h i18n.h main.h nav.h options.h scene.h search.h sysclock.h \
	theme.h toast.h ui.h wlist.h
frame.o: frame.c app.h ease.h fb.h frame.h frametime.h games.h gfx.h \
	ginfo.h gmeta.h i18n.h input.h kbd.h launch.h lift.h main.h motion.h \
	nav.h options.h overlay.h r3d.h ripple.h scene.h scenes.h sysclock.h \
	theme.h toast.h ui.h wlist.h
scenes.o: scenes.c app.h colors.h games.h gfx.h gmeta.h motion.h r3d.h \
	scene.h scenes.h theme.h
search.o: search.c app.h fb.h frame.h games.h gfx.h gmeta.h i18n.h \
	input.h kbd.h main.h scene.h search.h theme.h toast.h ui.h
options.o: options.c app.h colors.h games.h gfx.h ginfo.h gmeta.h \
	i18n.h input.h options.h ripple.h scene.h search.h settings.h theme.h \
	toast.h ui.h
launch.o: launch.c app.h egg.h fb.h frame.h games.h gfx.h gmeta.h \
	i18n.h ingame.h input.h launch.h main.h motion.h overlay.h r3d.h \
	scene.h scenes.h settings.h slide.h storage.h theme.h toast.h ui.h
games.o: games.c gamelist.h games.h gmeta.h i18n.h labels.h scene.h
gamelist.o: gamelist.c gamelist.h games.h gmeta.h scene.h
gmeta.o: gmeta.c gamelist.h games.h gmeta.h scene.h
labels.o: labels.c games.h gmeta.h labels.h scene.h tint.h
settings.o: settings.c games.h gmeta.h scene.h settings.h
kbd.o: kbd.c gfx.h i18n.h input.h kbd.h lift.h ripple.h theme.h
fb.o: fb.c fb.h games.h gfx.h gmeta.h scene.h
input.o: input.c games.h gmeta.h input.h overlay.h scene.h toast.h
gfx.o: gfx.c cjkfont.h font_roboto.h gfx.h
r3d.o: r3d.c gfx.h r3d.h scene.h tint.h
scene.o: scene.c scene.h
colors.o: colors.c colors.h games.h gmeta.h labels.h scene.h \
	settings.h tint.h
tint.o: tint.c i18n.h scene.h tint.h
ingame.o: ingame.c app.h display.h fb.h games.h gfx.h gmeta.h i18n.h \
	ingame.h input.h main.h overlay.h ripple.h scene.h theme.h toast.h
setmodel.o: setmodel.c scene.h setmodel.h
icons.o: icons.c gfx.h icons.h icons_data.h
sysconf.o: sysconf.c games.h gmeta.h scene.h sysconf.h
sysinfo.o: sysinfo.c battery.h games.h gmeta.h i18n.h main.h scene.h \
	sysinfo.h
slide.o: slide.c app.h blend.h games.h gfx.h gmeta.h motion.h scene.h \
	slide.h theme.h
wlist.o: wlist.c app.h ease.h games.h gfx.h gmeta.h i18n.h icons.h \
	input.h lift.h scene.h theme.h themecards.h wlist.h
nav.o: nav.c app.h apps.h ease.h frame.h frametime.h games.h gfx.h \
	gmeta.h i18n.h icons.h input.h launch.h main.h motion.h nav.h \
	overlay.h ripple.h scene.h setpages.h slide.h sysconf.h theme.h \
	toast.h ui.h wlist.h
setpages.o: setpages.c about.h custpage.h dispage.h ease.h i18n.h \
	icons.h nav.h setpages.h sysconf.h sysinfo.h syspage.h wlist.h
about.o: about.c about.h app.h ease.h egg.h games.h gfx.h gmeta.h \
	i18n.h input.h kbd.h legal.h nav.h scene.h sysconf.h sysinfo.h \
	theme.h toast.h ui.h wlist.h
legal.o: legal.c app.h ease.h games.h gfx.h gmeta.h input.h legal.h \
	nav.h scene.h theme.h wlist.h
radio.o: radio.c ease.h i18n.h nav.h radio.h wlist.h
widgetdemo.o: widgetdemo.c ease.h icons.h nav.h radio.h widgetdemo.h \
	wlist.h
theme.o: theme.c app.h bootfile.h frame.h games.h gfx.h gmeta.h \
	scene.h slide.h sysconf.h theme.h
motion.o: motion.c motion.h sysconf.h
sysclock.o: sysclock.c bootfile.h i18n.h main.h sysclock.h sysconf.h
display.o: display.c display.h games.h gmeta.h main.h scene.h
frametime.o: frametime.c app.h frametime.h games.h gfx.h gmeta.h \
	main.h scene.h sysconf.h theme.h
themecards.o: themecards.c app.h games.h gfx.h gmeta.h i18n.h icons.h \
	lift.h scene.h theme.h themecards.h
dispage.o: dispage.c dispage.h display.h ease.h i18n.h icons.h \
	motion.h nav.h radio.h sysconf.h theme.h toast.h ui.h wlist.h
syspage.o: syspage.c clockpick.h ease.h frametime.h i18n.h nav.h \
	radio.h reset.h sysclock.h sysconf.h syspage.h toast.h ui.h \
	widgetdemo.h wlist.h
clockpick.o: clockpick.c app.h clockpick.h ease.h games.h gfx.h \
	gmeta.h i18n.h input.h nav.h scene.h sysclock.h theme.h toast.h ui.h \
	wlist.h
reset.o: reset.c app.h apps.h colors.h display.h ease.h frametime.h \
	games.h gfx.h gmeta.h i18n.h input.h motion.h nav.h reset.h ripple.h \
	scene.h settings.h sysconf.h theme.h toast.h ui.h wlist.h
bootfile.o: bootfile.c bootfile.h games.h gmeta.h scene.h
toast.o: toast.c app.h ease.h games.h gfx.h gmeta.h layer.h main.h \
	motion.h scene.h theme.h toast.h
custpage.o: custpage.c app.h colors.h custpage.h ease.h games.h gfx.h \
	gmeta.h i18n.h input.h nav.h radio.h scene.h theme.h toast.h ui.h \
	wlist.h
stars.o: stars.c gfx.h stars.h
ginfo.o: ginfo.c app.h ease.h games.h gfx.h ginfo.h gmeta.h i18n.h \
	input.h motion.h scene.h stars.h theme.h toast.h ui.h
layer.o: layer.c blend.h gfx.h layer.h
overlay.o: overlay.c app.h ease.h games.h gfx.h gmeta.h icons.h \
	layer.h main.h motion.h overlay.h scene.h theme.h
battery.o: battery.c battery.h games.h gmeta.h scene.h
apps.o: apps.c app.h apps.h ease.h games.h gfx.h gmeta.h i18n.h \
	icons.h input.h launch.h lift.h motion.h ripple.h scene.h sysconf.h \
	theme.h toast.h ui.h
ease.o: ease.c ease.h
ripple.o: ripple.c app.h apps.h ease.h games.h gfx.h ginfo.h gmeta.h \
	layer.h main.h motion.h nav.h options.h ripple.h scene.h theme.h \
	wlist.h
lift.o: lift.c app.h ease.h games.h gfx.h gmeta.h lift.h motion.h \
	ripple.h scene.h theme.h
i18n.o: i18n.c app.h bootfile.h cjkfont.h frame.h games.h gfx.h \
	gmeta.h i18n.h i18n_data.h scene.h sysconf.h theme.h toast.h
cjkfont.o: cjkfont.c cjkfont.h games.h gmeta.h scene.h
storscan.o: storscan.c storscan.h
shelf.o: shelf.c gfx.h r3d.h scene.h shelf.h
storage.o: storage.c app.h colors.h ease.h frame.h games.h gfx.h \
	gmeta.h i18n.h input.h main.h nav.h r3d.h ripple.h scene.h setmodel.h \
	setpages.h settings.h shelf.h storage.h storscan.h sysinfo.h theme.h \
	toast.h ui.h wlist.h
egg.o: egg.c app.h ease.h egg.h games.h gfx.h gmeta.h i18n.h input.h \
	main.h motion.h nav.h r3d.h scene.h setmodel.h sfx.h shelf.h \
	sysconf.h theme.h toast.h ui.h wlist.h
sfx.o: sfx.c sfx.h

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

i18n_data.h: $(I18N_TSV) $(I18N_GEN)
	python3 -B $(I18N_GEN) $(I18N_DIR) $@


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
	rm -f $(PROGRAM) x7-frontend-host $(OBJS) i18n_data.h

.PHONY: all host install clean
