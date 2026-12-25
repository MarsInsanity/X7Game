################################################################################
#
# libretro-uae
#
################################################################################

LIBRETRO_UAE_VERSION = 49c7d1bf88fb75ed13da598d835ebf90e3e4f116
LIBRETRO_UAE_SITE = $(call github,angree,sf2000-uae-amiga-emulator,$(LIBRETRO_UAE_VERSION))
LIBRETRO_UAE_LICENSE = GPL-2.0, BSD-3-Clause (x7disks: MAME's IPF reader)
LIBRETRO_UAE_LICENSE_FILES = LICENSE
# zip archives are unpacked by x7disks with zlib (-lz)
LIBRETRO_UAE_DEPENDENCIES = zlib

define LIBRETRO_UAE_X7DISKS
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-disks/x7disks.c $(@D)/x7disks.c
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-disks/x7disks.h $(@D)/x7disks.h
endef
LIBRETRO_UAE_PRE_PATCH_HOOKS += LIBRETRO_UAE_X7DISKS

# libretro/core/core-mapper.cpp is CRLF in the repository while the patches
# are LF: strip the CRs before the patches are applied.
define LIBRETRO_UAE_LF
	$(SED) 's/\r$$//' $(@D)/libretro/core/core-mapper.cpp
endef
LIBRETRO_UAE_PRE_PATCH_HOOKS += LIBRETRO_UAE_LF

# C and C++ (the makefile links with $(CC); -lstdc++ is in the Makefile
# patch). platform=unix builds uae4all_libretro.so, installed as uae.
LIBRETRO_UAE_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_UAE_VERSION) | cut -c1-7)"'

define LIBRETRO_UAE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_UAE_MAKE_OPTS))
endef

define LIBRETRO_UAE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/uae4all_libretro.so,uae)
endef

$(eval $(generic-package))
