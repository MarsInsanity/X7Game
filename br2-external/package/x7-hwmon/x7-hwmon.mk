################################################################################
#
# x7-hwmon
#
################################################################################

X7_HWMON_VERSION = 1.0
X7_HWMON_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-hwmon/src
X7_HWMON_SITE_METHOD = local
X7_HWMON_LICENSE = GPL-3.0-or-later

# One set for build and install: x7-position depends on br2-external/common,
# which is not copied, so an install may find it changed and rebuild - with
# the target's compiler, never the host's cc
X7_HWMON_MAKE_OPTS = CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS)" \
	LDFLAGS="$(TARGET_LDFLAGS)" \
	EARLY_CFLAGS="$(X7_START_CFLAGS)" \
	EARLY_LDFLAGS="$(call X7_START_LDFLAGS,x7-early)" \
	X7_COMMON_DIR=$(BR2_EXTERNAL_X7GAME_PATH)/common

# Buildroot fills the build folder with rsync -u, which keeps a file that is
# newer there: one filled from another checkout can keep all its old sources,
# the Makefile too, and build the old program. So they are compared here. And
# -B: an old program built after the new sources' dates is not up to date
define X7_HWMON_BUILD_CMDS
	@for f in $(X7_HWMON_OVERRIDE_SRCDIR)/*.[ch] $(X7_HWMON_OVERRIDE_SRCDIR)/Makefile; do \
		cmp -s "$$f" "$(@D)/$${f##*/}" || { \
			echo "ERROR: $(@D)/$${f##*/} is not the source's: an old build folder. Run: make x7-hwmon-dirclean" >&2; \
			exit 1; }; \
	done
	$(TARGET_MAKE_ENV) $(MAKE) -B -C $(@D) $(X7_HWMON_MAKE_OPTS)
endef

define X7_HWMON_INSTALL_TARGET_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(X7_HWMON_MAKE_OPTS) \
		DESTDIR="$(TARGET_DIR)" PREFIX=/usr install
endef

$(eval $(generic-package))
