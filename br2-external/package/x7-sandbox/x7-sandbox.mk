################################################################################
#
# x7-sandbox
#
################################################################################

X7_SANDBOX_VERSION = 1.0
X7_SANDBOX_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-sandbox/src
X7_SANDBOX_SITE_METHOD = local
X7_SANDBOX_LICENSE = GPL-3.0-or-later

# The one user every app from the SD card runs as. X7DATA is mounted with
# gid=1000 (S05x7data), so this group may write the card where the box
# lets it; the user has no password, no home and no shell (no login).
define X7_SANDBOX_USERS
	apps 1000 apps 1000 * - - - X7 Game user apps
endef

define X7_SANDBOX_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define X7_SANDBOX_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
endef

$(eval $(generic-package))
