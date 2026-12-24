################################################################################
#
# libretro-quasi88
#
################################################################################

LIBRETRO_QUASI88_VERSION = f1a4c794db12206c8b399e95b3a4285ca3a05443
LIBRETRO_QUASI88_SITE = $(call github,libretro,quasi88-libretro,$(LIBRETRO_QUASI88_VERSION))
LIBRETRO_QUASI88_LICENSE = BSD-3-Clause, MAME non-commercial (its sound code), fmgen non-commercial (cisc)
LIBRETRO_QUASI88_LICENSE_FILES = LICENSE

# GIT_VERSION: git in the Buildroot source tree would report the X7 Game
# checkout around output/; give the pinned commit's short hash by hand.
LIBRETRO_QUASI88_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_QUASI88_VERSION) | cut -c1-7)"'

define LIBRETRO_QUASI88_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_QUASI88_MAKE_OPTS))
endef

define LIBRETRO_QUASI88_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/quasi88_libretro.so,quasi88)
endef

$(eval $(generic-package))
