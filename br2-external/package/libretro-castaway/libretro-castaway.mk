################################################################################
#
# libretro-castaway
#
################################################################################

LIBRETRO_CASTAWAY_VERSION = 69047525e0dc5a7c3d7e18319d473e32f33d3bd0
LIBRETRO_CASTAWAY_SITE = $(call github,angree,sf2000-atarist-emulator,$(LIBRETRO_CASTAWAY_VERSION))
LIBRETRO_CASTAWAY_LICENSE = GPL-2.0-or-later (Castaway/DCaSTaway), GPL-2.0-or-later (EmuTOS), BSD-3-Clause (x7disks: MAME's IPF reader)
LIBRETRO_CASTAWAY_LICENSE_FILES = LICENSE emutos-192k-1.4/doc/license.txt
# zip archives are unpacked by x7disks with zlib (-lz)
LIBRETRO_CASTAWAY_DEPENDENCIES = zlib

define LIBRETRO_CASTAWAY_X7DISKS
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-disks/x7disks.c $(@D)/x7disks.c
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-disks/x7disks.h $(@D)/x7disks.h
endef
LIBRETRO_CASTAWAY_PRE_PATCH_HOOKS += LIBRETRO_CASTAWAY_X7DISKS

# EmuTOS 1.4, the 192 KB UK image for 68000 STs: the core boots it when the
# player has no /share/bios/tos.rom. Its releases are on SourceForge only. The
# image is a finished file, so its source comes along for `make legal-info`.
LIBRETRO_CASTAWAY_EMUTOS_SITE = https://downloads.sourceforge.net/project/emutos/emutos/1.4
LIBRETRO_CASTAWAY_EXTRA_DOWNLOADS = \
	$(LIBRETRO_CASTAWAY_EMUTOS_SITE)/emutos-192k-1.4.zip \
	$(LIBRETRO_CASTAWAY_EMUTOS_SITE)/emutos-src-1.4.tar.gz

define LIBRETRO_CASTAWAY_EXTRACT_EMUTOS
	cd $(LIBRETRO_CASTAWAY_DL_DIR) && printf '%s  %s\n' \
		59abac06a2d29b0864c5a7cfb2af65f022c337aed34188e174a9a08cc737e4bc emutos-192k-1.4.zip \
		98977ab2593d9ab81d6fcf9629f6781369912e3fe05c224a35147d5665749702 emutos-src-1.4.tar.gz | \
		sha256sum -c -
	$(UNZIP) -d $(@D) $(LIBRETRO_CASTAWAY_DL_DIR)/emutos-192k-1.4.zip
endef
LIBRETRO_CASTAWAY_POST_EXTRACT_HOOKS += LIBRETRO_CASTAWAY_EXTRACT_EMUTOS

# C and C++ (the makefile links with $(CXX)). platform=unix builds
# castaway_libretro.so, installed as castaway; the EmuTOS image is the
# fallback TOS at /usr/share/castaway/etos192uk.img.
define LIBRETRO_CASTAWAY_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,)
endef

define LIBRETRO_CASTAWAY_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/castaway_libretro.so,castaway)
	$(INSTALL) -D -m 0644 $(@D)/emutos-192k-1.4/etos192uk.img $(TARGET_DIR)/usr/share/castaway/etos192uk.img
endef

$(eval $(generic-package))
