################################################################################
#
# libretro-gearboy
#
################################################################################

LIBRETRO_GEARBOY_VERSION = afe6b0533ce003d97148184db3731488a0064d25
LIBRETRO_GEARBOY_SITE = $(call github,drhelius,Gearboy,$(LIBRETRO_GEARBOY_VERSION))
LIBRETRO_GEARBOY_LICENSE = GPL-3.0-or-later, LGPL-2.1-or-later (Gb_Snd_Emu, Blip_Buffer), MIT (miniz)
LIBRETRO_GEARBOY_LICENSE_FILES = LICENSE src/audio/COPYING.LESSER THIRD_PARTY.md

# C++, the makefile is in platforms/libretro. LTO is on by default for unix
# here and links cleanly with the cross toolchain, so it is left on.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_GEARBOY_MAKE_OPTS = \
	GIT_VERSION=$(shell echo $(LIBRETRO_GEARBOY_VERSION) | cut -c1-7)

define LIBRETRO_GEARBOY_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platforms/libretro,Makefile,$(LIBRETRO_GEARBOY_MAKE_OPTS))
endef

define LIBRETRO_GEARBOY_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platforms/libretro/gearboy_libretro.so,gearboy)
endef

$(eval $(generic-package))
