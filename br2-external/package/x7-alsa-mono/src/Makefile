# libasound_module_pcm_x7mono.so: the mono mix of etc/asound.conf, an
# alsa-lib PCM plugin (built by Buildroot with the target toolchain)
CFLAGS ?= -O2
# override: Buildroot passes CFLAGS on the command line, which would drop a
# plain += (these are added after its flags). -DPIC: alsa-lib's headers
# then make SND_PCM_PLUGIN_SYMBOL define the symbol a loaded plugin is
# checked by (without it they register the plugin for a static link). No
# -fvisibility=hidden: alsa-lib looks both of the plugin's symbols up.
override CFLAGS += -Wall -Wextra -std=gnu11 -fPIC -DPIC
PREFIX ?= /usr
# alsa-lib's plugin directory (its ALSA_PLUGIN_DIR: $(libdir)/alsa-lib)
PLUGINDIR ?= $(PREFIX)/lib/alsa-lib

PLUGIN = libasound_module_pcm_x7mono.so

all: $(PLUGIN)

# -z defs: an alsa-lib built without extplug fails here, not at the first sound
$(PLUGIN): pcm_x7mono.c
	$(CC) $(CFLAGS) $(LDFLAGS) -shared -Wl,-soname,$(PLUGIN) -Wl,-z,defs \
		-o $@ pcm_x7mono.c -lasound

install: $(PLUGIN)
	install -D -m 0755 $(PLUGIN) $(DESTDIR)$(PLUGINDIR)/$(PLUGIN)

clean:
	rm -f $(PLUGIN)

.PHONY: all install clean
