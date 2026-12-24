################################################################################
#
# libretro-x1
#
################################################################################

LIBRETRO_X1_VERSION = b04001664e6f2620e04bc5408b3decda4a185f54
LIBRETRO_X1_SITE = $(call github,libretro,xmil-libretro,$(LIBRETRO_X1_VERSION))
LIBRETRO_X1_LICENSE = BSD-3-Clause
LIBRETRO_X1_LICENSE_FILES = LICENSE

define LIBRETRO_X1_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/libretro,Makefile.libretro)
endef

define LIBRETRO_X1_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/libretro/x1_libretro.so,x1)
endef

$(eval $(generic-package))
