################################################################################
#
# libretro-beetle-supergrafx
#
################################################################################

LIBRETRO_BEETLE_SUPERGRAFX_VERSION = 9c11dcd213a79d57d2c86313971631af801f2cdc
LIBRETRO_BEETLE_SUPERGRAFX_SITE = $(call github,libretro,beetle-supergrafx-libretro,$(LIBRETRO_BEETLE_SUPERGRAFX_VERSION))
LIBRETRO_BEETLE_SUPERGRAFX_LICENSE = GPL-2.0+
LIBRETRO_BEETLE_SUPERGRAFX_LICENSE_FILES = COPYING

# Mednafen's pce_fast with SuperGrafx: PC Engine games run on it too.
# The makefile asks the build machine's uname: IS_X86=0 (else -DARCH_X86 on
# an x86 PC) and HAVE_CDROM=0 (a real CD drive, which the console has not;
# disc images are read either way). GIT_VERSION: git would report the X7
# Game checkout around output/.
LIBRETRO_BEETLE_SUPERGRAFX_MAKE_OPTS = IS_X86=0 HAVE_CDROM=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_BEETLE_SUPERGRAFX_VERSION) | cut -c1-7)"'

define LIBRETRO_BEETLE_SUPERGRAFX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_BEETLE_SUPERGRAFX_MAKE_OPTS))
endef

define LIBRETRO_BEETLE_SUPERGRAFX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/mednafen_supergrafx_libretro.so,mednafen_supergrafx)
endef

$(eval $(generic-package))
