################################################################################
#
# libretro-castaway
#
################################################################################

LIBRETRO_CASTAWAY_VERSION = 69047525e0dc5a7c3d7e18319d473e32f33d3bd0
LIBRETRO_CASTAWAY_SITE = $(call github,angree,sf2000-atarist-emulator,$(LIBRETRO_CASTAWAY_VERSION))
LIBRETRO_CASTAWAY_LICENSE = GPL-2.0-or-later
LIBRETRO_CASTAWAY_LICENSE_FILES = LICENSE

# C and C++ (the makefile links with $(CXX)). platform=unix builds
# castaway_libretro.so, installed as castaway.
define LIBRETRO_CASTAWAY_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,)
endef

define LIBRETRO_CASTAWAY_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/castaway_libretro.so,castaway)
endef

$(eval $(generic-package))
