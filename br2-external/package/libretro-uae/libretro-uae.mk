################################################################################
#
# libretro-uae
#
################################################################################

LIBRETRO_UAE_VERSION = 47b36caf71fed979cece403a5ed2e80ef803f413
LIBRETRO_UAE_SITE = $(call github,X7-Game,sf2000-uae-amiga-emulator,$(LIBRETRO_UAE_VERSION))
LIBRETRO_UAE_LICENSE = GPL-2.0, BSD-3-Clause (x7disks: MAME's IPF reader)
LIBRETRO_UAE_LICENSE_FILES = LICENSE
# zip archives are unpacked by x7disks with zlib (-lz)
LIBRETRO_UAE_DEPENDENCIES = zlib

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
