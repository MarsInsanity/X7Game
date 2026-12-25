################################################################################
#
# libretro-beetle-lynx
#
################################################################################

LIBRETRO_BEETLE_LYNX_VERSION = fcdefcfb3c11d6d2e71be076a5d3df2e88ab73ed
LIBRETRO_BEETLE_LYNX_SITE = $(call github,libretro,beetle-lynx-libretro,$(LIBRETRO_BEETLE_LYNX_VERSION))
LIBRETRO_BEETLE_LYNX_LICENSE = GPL-2.0-or-later, Zlib (lynx, from Handy)
LIBRETRO_BEETLE_LYNX_LICENSE_FILES = COPYING mednafen/lynx/license.txt

# C++, no arch detection. The core reads lynxboot.img from the system
# folder; it has no battery save interface (Handy's .eeprom is not loaded).
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_BEETLE_LYNX_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_BEETLE_LYNX_VERSION) | cut -c1-7)"'

define LIBRETRO_BEETLE_LYNX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_BEETLE_LYNX_MAKE_OPTS))
endef

define LIBRETRO_BEETLE_LYNX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/mednafen_lynx_libretro.so,mednafen_lynx)
endef

$(eval $(generic-package))
