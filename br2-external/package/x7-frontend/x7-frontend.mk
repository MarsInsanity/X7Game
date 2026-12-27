################################################################################
#
# x7-frontend
#
################################################################################

X7_FRONTEND_VERSION = 1.0
X7_FRONTEND_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-frontend/src
X7_FRONTEND_SITE_METHOD = local
# OFL-1.1: the Roboto glyphs in src/font_roboto.h, the Noto Sans SC, JP,
# Arabic and Thai glyphs in assets/i18n/fonts/*.x7f
# stb_image.h (the Storage page's photo thumbnails, thumb.c): MIT or public
# domain, its licence at the end of the file
X7_FRONTEND_LICENSE = GPL-3.0-or-later, OFL-1.1, MIT or Unlicense (stb_image)
X7_FRONTEND_LICENSE_FILES = OFL-Roboto.txt OFL-NotoSansSC.txt \
	OFL-NotoSansJP.txt OFL-NotoSansArabic.txt OFL-NotoSansThai.txt \
	LICENSE.stb_image
# the models, the translations and their tools live outside the package
# (repository root)
X7_FRONTEND_ROOT = $(BR2_EXTERNAL_X7GAME_PATH)/..
X7_FRONTEND_FONTS = $(X7_FRONTEND_ROOT)/assets/i18n/fonts

# One set of variables for every make call: an install whose dependencies
# reach a source (a touched TSV makes i18n_data.h, and with it objects, out
# of date) must rebuild with the target's compiler and flags, never with
# the host's cc
X7_FRONTEND_MAKE_OPTS = CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS)" \
	LDFLAGS="$(TARGET_LDFLAGS)" AR="$(TARGET_AR)" NM="$(TARGET_NM)" \
	OBJCOPY="$(TARGET_OBJCOPY)" \
	FRONTEND_CFLAGS="$(X7_START_CFLAGS)" \
	FRONTEND_LDFLAGS="$(call X7_START_LDFLAGS,x7-frontend)" \
	I18N_DIR=$(X7_FRONTEND_ROOT)/assets/i18n \
	I18N_GEN=$(X7_FRONTEND_ROOT)/tools/i18n/gen.py \
	X7_COMMON_DIR=$(BR2_EXTERNAL_X7GAME_PATH)/common

# Buildroot fills the build folder with rsync -u, which keeps a file that is
# newer there: one filled from another checkout can keep its old sources, the
# Makefile too, and build the old program. So they are compared here, but for
# i18n_data.h, which the build makes
define X7_FRONTEND_BUILD_CMDS
	@for f in $(X7_FRONTEND_OVERRIDE_SRCDIR)/*.[ch] $(X7_FRONTEND_OVERRIDE_SRCDIR)/*.sh $(X7_FRONTEND_OVERRIDE_SRCDIR)/Makefile; do \
		test "$${f##*/}" = i18n_data.h || cmp -s "$$f" "$(@D)/$${f##*/}" || { \
			echo "ERROR: $(@D)/$${f##*/} is not the source's: an old build folder. Run: make x7-frontend-dirclean" >&2; \
			exit 1; }; \
	done
	# objects of a PC test build ("make host" in src/) come along with
	# the local copy, and would be newer than the sources
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) clean
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(X7_FRONTEND_MAKE_OPTS)
	python3 -B $(X7_FRONTEND_ROOT)/tools/frontend/mkmodels.py \
		$(X7_FRONTEND_ROOT)/assets/models $(@D)/models
endef

define X7_FRONTEND_INSTALL_TARGET_CMDS
	# the same variables as the build: install's dependencies reach
	# i18n_data.h, whose default paths only exist in the repository, and
	# anything rebuilt must be the target's. This also puts x7ui and
	# x7-files (the File Manager) in /usr/bin and x7ui.sh in /usr/share/x7game.
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(X7_FRONTEND_MAKE_OPTS) \
		DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models
	for f in $(@D)/models/*.x7s; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/; \
		fi; \
	done
	# the fonts' licences travel with them: the Third party licenses page
	# of the Settings reads these files
	for f in OFL-Roboto.txt OFL-NotoSansSC.txt OFL-NotoSansJP.txt \
		 OFL-NotoSansArabic.txt OFL-NotoSansThai.txt; do \
		$(INSTALL) -D -m 0644 $(@D)/$$f \
			$(TARGET_DIR)/usr/share/x7game/licenses/$$f; \
	done
	# the Chinese, Japanese, Arabic and Thai glyphs, mapped by the frontend
	# at start
	for f in NotoSansSC.x7f NotoSansJP.x7f NotoSansArabic.x7f \
		 NotoSansThai.x7f; do \
		$(INSTALL) -D -m 0644 $(X7_FRONTEND_FONTS)/$$f \
			$(TARGET_DIR)/usr/share/x7game/frontend/fonts/$$f; \
	done
	# the UI sounds, read by the frontend as they are first played
	# (assets/sfx: tools/sfx/mksfx.py makes them)
	for f in $(X7_FRONTEND_ROOT)/assets/sfx/*.wav; do \
		$(INSTALL) -D -m 0644 "$$f" \
			$(TARGET_DIR)/usr/share/x7game/frontend/sfx/$$(basename "$$f"); \
	done
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models/settings
	for f in $(@D)/models/settings/*.x7m; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/settings/; \
		fi; \
	done
	# the BIOS checklist's one source of truth (checksums only, never
	# any BIOS data)
	$(INSTALL) -D -m 0644 $(X7_FRONTEND_ROOT)/assets/bios/bios.tsv \
		$(TARGET_DIR)/usr/share/x7game/frontend/bios.tsv
	# the Game Switcher's picture frame (frame3d.c)
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models/switcher
	for f in $(@D)/models/switcher/*.x7p; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/switcher/; \
		fi; \
	done
	# the folder the game list shows for a sub-folder (foldermodel.c)
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/x7game/frontend/models/folder
	for f in $(@D)/models/folder/*.x7f; do \
		if [ -e "$$f" ]; then \
			$(INSTALL) -m 0644 "$$f" $(TARGET_DIR)/usr/share/x7game/frontend/models/folder/; \
		fi; \
	done
endef

# x7-thumb (the photo previews' decoder, installed by the Makefile's
# install): root's, not writable by anyone else, never setuid (it starts
# as the frontend's root and drops to nobody itself)
define X7_FRONTEND_PERMISSIONS
	/usr/libexec/x7-thumb f 0755 0 0 - - - - -
endef

# libx7ui.a, x7ui.h and the licences an app linking it ships (in
# usr/share/x7ui/licenses): in the sysroot, so the SDK (make sdk) carries
# them
X7_FRONTEND_INSTALL_STAGING = YES

define X7_FRONTEND_INSTALL_STAGING_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(X7_FRONTEND_MAKE_OPTS) \
		DESTDIR="$(STAGING_DIR)" PREFIX=/usr \
		X7_LICENSE=$(X7_FRONTEND_ROOT)/LICENSE install-sdk
endef

$(eval $(generic-package))