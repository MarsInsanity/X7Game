################################################################################
#
# x7-frontend
#
################################################################################

X7_FRONTEND_VERSION = 1.0
X7_FRONTEND_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-frontend/src
X7_FRONTEND_SITE_METHOD = local
# OFL-1.1: the Roboto glyphs in src/font_roboto.h
X7_FRONTEND_LICENSE = GPL-3.0-or-later, OFL-1.1
X7_FRONTEND_LICENSE_FILES = OFL-Roboto.txt
# the models and their packer live outside the package (repository root)
X7_FRONTEND_ROOT = $(BR2_EXTERNAL_X7GAME_PATH)/..

define X7_FRONTEND_BUILD_CMDS
	# objects of a PC test build ("make host" in src/) come along with
	# the local copy, and would be newer than the sources
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)"
	python3 -B $(X7_FRONTEND_ROOT)/tools/frontend/mkmodels.py \
		$(X7_FRONTEND_ROOT)/assets/models $(@D)/models
endef

define X7_FRONTEND_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models
	for f in $(@D)/models/*.x7s; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/; \
		fi; \
	done
	# the font's licence travels with it: the Third party licenses page of
	# the Settings reads this file
	$(INSTALL) -D -m 0644 $(@D)/OFL-Roboto.txt \
		$(TARGET_DIR)/usr/share/x7game/licenses/OFL-Roboto.txt
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models/settings
	for f in $(@D)/models/settings/*.x7m; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/settings/; \
		fi; \
	done
endef

$(eval $(generic-package))