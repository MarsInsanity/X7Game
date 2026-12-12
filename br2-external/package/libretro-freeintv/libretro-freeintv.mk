################################################################################
#
# libretro-freeintv
#
################################################################################

LIBRETRO_FREEINTV_VERSION = 23fdc03330c31dc7c866ef216a74baf25e4095e5
LIBRETRO_FREEINTV_SITE = $(call github,libretro,FreeIntv,$(LIBRETRO_FREEINTV_VERSION))
LIBRETRO_FREEINTV_LICENSE = GPL-2.0-or-later
LIBRETRO_FREEINTV_LICENSE_FILES = LICENSE

# C, no arch detection. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_FREEINTV_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_FREEINTV_VERSION) | cut -c1-7)"'

define LIBRETRO_FREEINTV_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_FREEINTV_MAKE_OPTS))
endef

define LIBRETRO_FREEINTV_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/freeintv_libretro.so,freeintv)
endef

$(eval $(generic-package))
