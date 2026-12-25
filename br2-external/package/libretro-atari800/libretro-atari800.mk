################################################################################
#
# libretro-atari800
#
################################################################################

LIBRETRO_ATARI800_VERSION = 6e9be66945185083ad5eb58c19c22383a54b9f41
LIBRETRO_ATARI800_SITE = $(call github,libretro,libretro-atari800,$(LIBRETRO_ATARI800_VERSION))
# The Altirra OS and BASIC ROM replacements are compiled in. Avery Lee's
# notice in every one of their .c files permits copying and distribution
# without royalty provided the copyright notice and notice are preserved.
LIBRETRO_ATARI800_LICENSE = GPL-2.0-or-later (core), Altirra ROMs (Avery Lee, permissive notice)
LIBRETRO_ATARI800_LICENSE_FILES = atari800/COPYING atari800/src/roms/altirraos_800.c atari800/src/roms/altirraos_xl.c atari800/src/roms/altirra_basic.c atari800/src/roms/altirra_5200_os.c

# libretro/core-mapper.c has CRLF line ends; the patch is LF (like the rest of
# our files).
define LIBRETRO_ATARI800_LF
	$(SED) 's/\r$$//' $(@D)/libretro/core-mapper.c
endef
LIBRETRO_ATARI800_PRE_PATCH_HOOKS += LIBRETRO_ATARI800_LF

# GIT_VERSION: git in the Buildroot source tree would report the X7 Game
# checkout around output/; give the pinned commit's short hash by hand.
LIBRETRO_ATARI800_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_ATARI800_VERSION) | cut -c1-7)"'

define LIBRETRO_ATARI800_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_ATARI800_MAKE_OPTS))
endef

# Atari800.rmp: physical SELECT stands for L3 (the core's virtual keyboard),
# and the Atari's SELECT console key moves to L2. x7-launch copies the remaps
# folder to /share/system/retroarch/remaps/<library_name>/ at first start.
define LIBRETRO_ATARI800_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/atari800_libretro.so,atari800)
	$(INSTALL) -D -m 0644 $(LIBRETRO_ATARI800_PKGDIR)/Atari800.rmp \
		$(TARGET_DIR)/usr/share/x7game/retroarch-remaps/Atari800.rmp
endef

$(eval $(generic-package))
