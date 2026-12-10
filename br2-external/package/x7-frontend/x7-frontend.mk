################################################################################
#
# x7-frontend
#
################################################################################

X7_FRONTEND_VERSION = 1.0
X7_FRONTEND_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-frontend/src
X7_FRONTEND_SITE_METHOD = local
# OFL-1.1: the Roboto glyphs in src/font_roboto.h, the Noto Sans SC and JP
# glyphs in assets/i18n/fonts/*.x7f
X7_FRONTEND_LICENSE = GPL-3.0-or-later, OFL-1.1
X7_FRONTEND_LICENSE_FILES = OFL-Roboto.txt OFL-NotoSansSC.txt \
	OFL-NotoSansJP.txt
# the models, the translations and their tools live outside the package
# (repository root)
X7_FRONTEND_ROOT = $(BR2_EXTERNAL_X7GAME_PATH)/..
X7_FRONTEND_FONTS = $(X7_FRONTEND_ROOT)/assets/i18n/fonts

define X7_FRONTEND_BUILD_CMDS
	# objects of a PC test build ("make host" in src/) come along with
	# the local copy, and would be newer than the sources
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) CC="$(TARGET_CC)" \
		CFLAGS="$(TARGET_CFLAGS)" LDFLAGS="$(TARGET_LDFLAGS)" \
		I18N_DIR=$(X7_FRONTEND_ROOT)/assets/i18n \
		I18N_GEN=$(X7_FRONTEND_ROOT)/tools/i18n/gen.py
	python3 -B $(X7_FRONTEND_ROOT)/tools/frontend/mkmodels.py \
		$(X7_FRONTEND_ROOT)/assets/models $(@D)/models
endef

define X7_FRONTEND_INSTALL_TARGET_CMDS
	# the same translation inputs as the build: install's dependencies
	# reach i18n_data.h, whose default paths only exist in the repository
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) DESTDIR="$(TARGET_DIR)" PREFIX=/usr \
		I18N_DIR=$(X7_FRONTEND_ROOT)/assets/i18n \
		I18N_GEN=$(X7_FRONTEND_ROOT)/tools/i18n/gen.py install
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models
	for f in $(@D)/models/*.x7s; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/; \
		fi; \
	done
	# the fonts' licences travel with them: the Third party licenses page
	# of the Settings reads these files
	for f in OFL-Roboto.txt OFL-NotoSansSC.txt OFL-NotoSansJP.txt; do \
		$(INSTALL) -D -m 0644 $(@D)/$$f \
			$(TARGET_DIR)/usr/share/x7game/licenses/$$f; \
	done
	# the Chinese and Japanese glyphs, mapped by the frontend at start
	for f in NotoSansSC.x7f NotoSansJP.x7f; do \
		$(INSTALL) -D -m 0644 $(X7_FRONTEND_FONTS)/$$f \
			$(TARGET_DIR)/usr/share/x7game/frontend/fonts/$$f; \
	done
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models/settings
	for f in $(@D)/models/settings/*.x7m; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/settings/; \
		fi; \
	done
endef

$(eval $(generic-package))