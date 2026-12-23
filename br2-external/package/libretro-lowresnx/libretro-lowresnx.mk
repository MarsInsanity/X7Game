################################################################################
#
# libretro-lowresnx
#
################################################################################

LIBRETRO_LOWRESNX_VERSION = 63d5988f74e1eea2ecd6ea0445a8ce260b0a9822
LIBRETRO_LOWRESNX_SITE = $(call github,timoinutilis,lowres-nx,$(LIBRETRO_LOWRESNX_VERSION))
LIBRETRO_LOWRESNX_LICENSE = Zlib
LIBRETRO_LOWRESNX_LICENSE_FILES = LICENSE

# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_LOWRESNX_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_LOWRESNX_VERSION) | cut -c1-7)"'

define LIBRETRO_LOWRESNX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platform/LibRetro,Makefile,$(LIBRETRO_LOWRESNX_MAKE_OPTS))
endef

define LIBRETRO_LOWRESNX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platform/LibRetro/lowresnx_libretro.so,lowresnx)
endef

$(eval $(generic-package))
