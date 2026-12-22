# x7-hwmon, x7-datapart, x7-padd, x7-browser, x7-fbspeed, x7-perfstat,
# x7-position and x7-keyheld (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags)
override CFLAGS += -Wall -Wextra -Wno-unused-parameter -std=gnu11
PREFIX ?= /usr

PROGRAMS = x7-hwmon x7-datapart x7-padd x7-browser x7-fbspeed x7-perfstat \
	x7-position x7-keyheld

all: $(PROGRAMS)

%: %.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

# x7-perfstat uses llround()
x7-perfstat: x7-perfstat.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< -lm

# x7-position shares the saved positions' files with the frontend:
# br2-external/common, outside this folder (the Buildroot package passes the
# path, this is the source tree's). Only what it calls is linked in
X7_COMMON_DIR ?= ../../../common
x7-position: x7-position.c $(X7_COMMON_DIR)/x7pos.c $(X7_COMMON_DIR)/x7pos.h
	$(CC) $(CFLAGS) -I$(X7_COMMON_DIR) -ffunction-sections $(LDFLAGS) \
		-Wl,--gc-sections -o $@ x7-position.c $(X7_COMMON_DIR)/x7pos.c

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
