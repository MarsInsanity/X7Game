################################################################################
#
# libretro-bluemsx
#
################################################################################

LIBRETRO_BLUEMSX_VERSION = 75de53a3c851e1e951f09add6b59314cdf06b46b
LIBRETRO_BLUEMSX_SITE = $(call github,libretro,blueMSX-libretro,$(LIBRETRO_BLUEMSX_VERSION))
LIBRETRO_BLUEMSX_LICENSE = Zlib (blueMSX), GPL-2.0-or-later (openMSX parts), BSD-2-Clause (C-BIOS)
LIBRETRO_BLUEMSX_LICENSE_FILES = license.txt

# C and C++ (linked with g++). GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_BLUEMSX_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_BLUEMSX_VERSION) | cut -c1-7)"'

define LIBRETRO_BLUEMSX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_BLUEMSX_MAKE_OPTS))
endef

# The core reads Machines/ and Databases/ from the system folder
# (/share/bios). Only the ROM databases and the three C-BIOS machines
# (free BIOS ROMs, BSD-2-Clause, cbios.txt alongside) are installed:
# the repository's other machines carry copyrighted BIOS ROMs.
# x7-launch copies this set into /share/bios when it is missing there.
LIBRETRO_BLUEMSX_CBIOS = "MSX - C-BIOS" "MSX2 - C-BIOS" "MSX2+ - C-BIOS"

define LIBRETRO_BLUEMSX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/bluemsx_libretro.so,bluemsx)
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/bluemsx/Databases \
		$(TARGET_DIR)/usr/share/bluemsx/Machines
	$(INSTALL) -m 0644 $(@D)/system/bluemsx/Databases/*.xml \
		$(TARGET_DIR)/usr/share/bluemsx/Databases/
	for m in $(LIBRETRO_BLUEMSX_CBIOS); do \
		$(INSTALL) -d -m 0755 "$(TARGET_DIR)/usr/share/bluemsx/Machines/$$m" && \
		$(INSTALL) -m 0644 "$(@D)/system/bluemsx/Machines/$$m"/* \
			"$(TARGET_DIR)/usr/share/bluemsx/Machines/$$m/" || exit 1; \
	done
endef

$(eval $(generic-package))
