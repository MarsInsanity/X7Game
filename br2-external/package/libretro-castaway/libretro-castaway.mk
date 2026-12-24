################################################################################
#
# libretro-castaway
#
################################################################################

LIBRETRO_CASTAWAY_VERSION = 69047525e0dc5a7c3d7e18319d473e32f33d3bd0
LIBRETRO_CASTAWAY_SITE = $(call github,angree,sf2000-atarist-emulator,$(LIBRETRO_CASTAWAY_VERSION))
LIBRETRO_CASTAWAY_LICENSE = GPL-2.0-or-later (Castaway/DCaSTaway), GPL-2.0 (EmuTOS 1.4 image)
LIBRETRO_CASTAWAY_LICENSE_FILES = LICENSE emutos-192k-1.4/doc/license.txt

# EmuTOS 1.4 (GPL-2.0), the 192 KB UK image for 68000 STs: the core boots it
# when the player has no /share/bios/tos.rom. EmuTOS's release archives are
# on SourceForge only (https://github.com/emutos/emutos has the source, no
# release asset of the archive): emutos-192k-1.4.zip, SHA-256
# 59abac06a2d29b0864c5a7cfb2af65f022c337aed34188e174a9a08cc737e4bc.
LIBRETRO_CASTAWAY_EXTRA_DOWNLOADS = https://downloads.sourceforge.net/project/emutos/emutos/1.4/emutos-192k-1.4.zip

define LIBRETRO_CASTAWAY_EXTRACT_EMUTOS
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
