################################################################################
#
# libretro-beetle-pcfx
#
################################################################################

LIBRETRO_BEETLE_PCFX_VERSION = c1650bad5fbdcc3c3ccd45e29e3983e1ccf16cff
LIBRETRO_BEETLE_PCFX_SITE = $(call github,libretro,beetle-pcfx-libretro,$(LIBRETRO_BEETLE_PCFX_VERSION))
LIBRETRO_BEETLE_PCFX_LICENSE = GPL-2.0+
LIBRETRO_BEETLE_PCFX_LICENSE_FILES = COPYING

# The makefile asks the build machine's uname: IS_X86=0 (else -DARCH_X86 on
# an x86 PC) and HAVE_CDROM=0 (a real CD drive, which the console has not;
# disc images are read either way). GIT_VERSION: git would report the X7
# Game checkout around output/.
LIBRETRO_BEETLE_PCFX_MAKE_OPTS = IS_X86=0 HAVE_CDROM=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_BEETLE_PCFX_VERSION) | cut -c1-7)"'

define LIBRETRO_BEETLE_PCFX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_BEETLE_PCFX_MAKE_OPTS))
endef

define LIBRETRO_BEETLE_PCFX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/mednafen_pcfx_libretro.so,mednafen_pcfx)
endef

$(eval $(generic-package))
