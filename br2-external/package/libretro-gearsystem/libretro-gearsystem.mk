################################################################################
#
# libretro-gearsystem
#
################################################################################

LIBRETRO_GEARSYSTEM_VERSION = 113f02eb79834a746df4c036dac1b60d92e4c30b
LIBRETRO_GEARSYSTEM_SITE = $(call github,drhelius,Gearsystem,$(LIBRETRO_GEARSYSTEM_VERSION))
LIBRETRO_GEARSYSTEM_LICENSE = GPL-3.0-or-later, Genesis Plus GX non-commercial (YM2413, n-c), LGPL-2.1-or-later (Sms_Snd_Emu, Blip_Buffer), GPL-2.0-or-later (Stereo_Buffer), MIT (miniz)
LIBRETRO_GEARSYSTEM_LICENSE_FILES = LICENSE src/audio/emu2413/LICENSE.txt src/audio/COPYING.LESSER THIRD_PARTY.md

# The bundled YM2413 file is under the Genesis Plus GX non-commercial
# licence (src/audio/emu2413/LICENSE.txt); shipping it is settled.
# C++, the makefile is in platforms/libretro. LTO default on unix links
# cleanly. GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_GEARSYSTEM_MAKE_OPTS = \
	GIT_VERSION=$(shell echo $(LIBRETRO_GEARSYSTEM_VERSION) | cut -c1-7)

define LIBRETRO_GEARSYSTEM_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platforms/libretro,Makefile,$(LIBRETRO_GEARSYSTEM_MAKE_OPTS))
endef

define LIBRETRO_GEARSYSTEM_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platforms/libretro/gearsystem_libretro.so,gearsystem)
endef

$(eval $(generic-package))
