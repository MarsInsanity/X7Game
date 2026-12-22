# x7-hwmon, x7-datapart, x7-padd, x7-browser, x7-fbspeed, x7-perfstat,
# x7-position and x7-keyheld (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11
PREFIX ?= /usr

# x7-hwmon is one program in several files, a job each (hwmon.h: what they
# share)
HWMON_SOURCES = x7-hwmon.c hwmon-util.c hwmon-input.c hwmon-audio.c \
	hwmon-light.c hwmon-osd.c hwmon-power.c hwmon-standby.c \
	hwmon-battery.c hwmon-batstate.c hwmon-battlog.c hwmon-ports.c

PROGRAMS = x7-hwmon x7-datapart x7-padd x7-browser x7-fbspeed x7-perfstat \
	x7-position x7-keyheld

all: $(PROGRAMS)

%: %.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

x7-hwmon: $(HWMON_SOURCES) hwmon.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(HWMON_SOURCES)

# x7-perfstat uses llround()
x7-perfstat: x7-perfstat.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< -lm

install: $(PROGRAMS)
	install -D -m 0755 x7-hwmon $(DESTDIR)$(PREFIX)/bin/x7-hwmon
	install -D -m 0755 x7-datapart $(DESTDIR)$(PREFIX)/sbin/x7-datapart
	install -D -m 0755 x7-padd $(DESTDIR)$(PREFIX)/sbin/x7-padd
	install -D -m 0755 x7-browser $(DESTDIR)$(PREFIX)/bin/x7-browser
	install -D -m 0755 x7-fbspeed $(DESTDIR)$(PREFIX)/bin/x7-fbspeed
	install -D -m 0755 x7-perfstat $(DESTDIR)$(PREFIX)/bin/x7-perfstat
	install -D -m 0755 x7-position $(DESTDIR)$(PREFIX)/libexec/x7-position
	install -D -m 0755 x7-keyheld $(DESTDIR)$(PREFIX)/libexec/x7-keyheld

clean:
	rm -f $(PROGRAMS)

.PHONY: all install clean
