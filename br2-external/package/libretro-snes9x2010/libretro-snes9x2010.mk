################################################################################
#
# libretro-snes9x2010
#
################################################################################

LIBRETRO_SNES9X2010_VERSION = 7ed573616f6d2048634d9408d73b201fe51c0cb7
LIBRETRO_SNES9X2010_SITE = $(call github,libretro,snes9x2010,$(LIBRETRO_SNES9X2010_VERSION))
LIBRETRO_SNES9X2010_LICENSE = Snes9x non-commercial (n-c)
LIBRETRO_SNES9X2010_LICENSE_FILES = LICENSE.txt

# Plain C. LTO= (the makefile's default, given so that it stays): link-time
# optimisation makes objects that do not link into a shared library here.
# LIBM=-lm: the makefile sets LIBM= (it believes no math is used), but the
# unix build links ceilf from libretro-common, so dlopen fails without libm.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_SNES9X2010_MAKE_OPTS = \
	LTO= \
	LIBM=-lm \
	GIT_VERSION='" $(shell echo $(LIBRETRO_SNES9X2010_VERSION) | cut -c1-7)"'

define LIBRETRO_SNES9X2010_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_SNES9X2010_MAKE_OPTS))
endef

define LIBRETRO_SNES9X2010_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/snes9x2010_libretro.so,snes9x2010)
endef

$(eval $(generic-package))
