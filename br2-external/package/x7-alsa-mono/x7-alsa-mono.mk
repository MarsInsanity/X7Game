################################################################################
#
# x7-alsa-mono
#
################################################################################

X7_ALSA_MONO_VERSION = 1.0
X7_ALSA_MONO_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-alsa-mono/src
X7_ALSA_MONO_SITE_METHOD = local
# alsa-lib loads it into every program that plays sound (the ports too):
# alsa-lib's own licence
X7_ALSA_MONO_LICENSE = LGPL-2.1+
X7_ALSA_MONO_DEPENDENCIES = alsa-lib

define X7_ALSA_MONO_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
endef

define X7_ALSA_MONO_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
endef

$(eval $(generic-package))
