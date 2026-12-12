################################################################################
#
# libretro-beetle-vb
#
################################################################################

LIBRETRO_BEETLE_VB_VERSION = 3d8052cfee21bf3987545edc684c37f150155d4f
LIBRETRO_BEETLE_VB_SITE = $(call github,libretro,beetle-vb-libretro,$(LIBRETRO_BEETLE_VB_VERSION))
LIBRETRO_BEETLE_VB_LICENSE = GPL-2.0-or-later
LIBRETRO_BEETLE_VB_LICENSE_FILES = COPYING

# C++, no arch detection outside the Raspberry Pi and classic platforms.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_BEETLE_VB_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_BEETLE_VB_VERSION) | cut -c1-7)"'

define LIBRETRO_BEETLE_VB_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_BEETLE_VB_MAKE_OPTS))
endef

define LIBRETRO_BEETLE_VB_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/mednafen_vb_libretro.so,mednafen_vb)
endef

$(eval $(generic-package))
