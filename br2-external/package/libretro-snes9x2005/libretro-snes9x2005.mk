################################################################################
#
# libretro-snes9x2005
#
################################################################################

LIBRETRO_SNES9X2005_VERSION = fa75546b042374464535a16578b9149046fa447d
LIBRETRO_SNES9X2005_SITE = $(call github,X7-Game,snes9x2005,$(LIBRETRO_SNES9X2005_VERSION))
LIBRETRO_SNES9X2005_LICENSE = Snes9x non-commercial
LIBRETRO_SNES9X2005_LICENSE_FILES = copyright

# X7 Game's fork (docs/SNES9X2005-PERF.md). -mdspr2: the drawing, the sound
# mixer and the Super FX recompiler use the 74K's DSP ASE. USE_BLARGG_APU
# stays 0: the faster core, built as snes9x2005_libretro.so (1 would make the
# "_plus" one, which has none of the fork's CPU loops). GIT_VERSION: git would
# report the X7 Game checkout around output/.
LIBRETRO_SNES9X2005_MAKE_OPTS = \
	CC="$(TARGET_CC) $(X7_LIBRETRO_CC_FLAGS) -mdspr2" \
	USE_BLARGG_APU=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_SNES9X2005_VERSION) | cut -c1-7)"'

define LIBRETRO_SNES9X2005_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_SNES9X2005_MAKE_OPTS))
endef

define LIBRETRO_SNES9X2005_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/snes9x2005_libretro.so,snes9x2005)
endef

$(eval $(generic-package))
