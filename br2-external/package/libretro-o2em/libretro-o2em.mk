################################################################################
#
# libretro-o2em
#
################################################################################

LIBRETRO_O2EM_VERSION = 679d6fec04963f6e70a7ec217e3d0ebb1fe472fc
LIBRETRO_O2EM_SITE = $(call github,libretro,libretro-o2em,$(LIBRETRO_O2EM_VERSION))
LIBRETRO_O2EM_LICENSE = Artistic-2.0
LIBRETRO_O2EM_LICENSE_FILES = COPYING

# C, no arch detection. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_O2EM_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_O2EM_VERSION) | cut -c1-7)"'

define LIBRETRO_O2EM_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_O2EM_MAKE_OPTS))
endef

define LIBRETRO_O2EM_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/o2em_libretro.so,o2em)
endef

$(eval $(generic-package))
