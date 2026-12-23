################################################################################
#
# libretro-nestopia
#
################################################################################

LIBRETRO_NESTOPIA_VERSION = d071ee07c39b5501bb7de5122beae05e11649fc6
LIBRETRO_NESTOPIA_SITE = $(call github,libretro,nestopia,$(LIBRETRO_NESTOPIA_VERSION))
LIBRETRO_NESTOPIA_LICENSE = GPL-2.0-or-later, LGPL-2.1-or-later (nes_ntsc)
LIBRETRO_NESTOPIA_LICENSE_FILES = COPYING README.md

# C++, the makefile is in libretro/. Its unix target needs nothing for this
# CPU. The game database (NstDatabase.xml) is compiled into the core.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_NESTOPIA_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_NESTOPIA_VERSION) | cut -c1-7)"'

define LIBRETRO_NESTOPIA_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/libretro,Makefile,$(LIBRETRO_NESTOPIA_MAKE_OPTS))
endef

define LIBRETRO_NESTOPIA_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/libretro/nestopia_libretro.so,nestopia)
endef

$(eval $(generic-package))
