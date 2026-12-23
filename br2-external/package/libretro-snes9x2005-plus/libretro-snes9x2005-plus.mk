################################################################################
#
# libretro-snes9x2005-plus
#
################################################################################

# The source of libretro-snes9x2005, built with the other sound chip: keep
# both at the same commit.
LIBRETRO_SNES9X2005_PLUS_VERSION = a79dfe9047e7fec58808aefe48ad2bf499c7af11
LIBRETRO_SNES9X2005_PLUS_SITE = $(call github,libretro,snes9x2005,$(LIBRETRO_SNES9X2005_PLUS_VERSION))
LIBRETRO_SNES9X2005_PLUS_LICENSE = Snes9x non-commercial, MIT (libretro port), GPL-2.0-or-later (parts)
LIBRETRO_SNES9X2005_PLUS_LICENSE_FILES = copyright

# Plain C, as libretro-snes9x2005. USE_BLARGG_APU=1: blargg's sound chip, more
# accurate and slower; the makefile then names the core snes9x2005_plus.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_SNES9X2005_PLUS_MAKE_OPTS = \
	USE_BLARGG_APU=1 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_SNES9X2005_PLUS_VERSION) | cut -c1-7)"'

define LIBRETRO_SNES9X2005_PLUS_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_SNES9X2005_PLUS_MAKE_OPTS))
endef

define LIBRETRO_SNES9X2005_PLUS_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/snes9x2005_plus_libretro.so,snes9x2005_plus)
endef

$(eval $(generic-package))
