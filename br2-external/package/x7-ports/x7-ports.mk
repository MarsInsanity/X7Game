################################################################################
#
# x7-ports
#
################################################################################

X7_PORTS_VERSION = 1.0
X7_PORTS_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-ports/src
X7_PORTS_SITE_METHOD = local
# x7-tfdriver.so is loaded into the ports' own processes: a permissive
# licence, like SDL's (cubevol shares its code; video_player is a script)
X7_PORTS_LICENSE = Zlib

define X7_PORTS_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define X7_PORTS_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
endef

$(eval $(generic-package))

ifeq ($(BR2_PACKAGE_X7_PORTS),y)
# The ports start SDL 2 with SDL_VIDEODRIVER=dummy (they draw through
# x7-tfdriver.so), which Buildroot's sdl2 leaves out; the last option given
# to configure wins. (The options are expanded when sdl2 is configured, so
# the order the .mk files are read in does not matter.)
SDL2_CONF_OPTS += --enable-video-dummy
endif
