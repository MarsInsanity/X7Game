################################################################################
#
# libretro-pokemini
#
################################################################################

LIBRETRO_POKEMINI_VERSION = 132111b76343559860532a1ccc094f93f1ed5650
LIBRETRO_POKEMINI_SITE = $(call github,libretro,PokeMini,$(LIBRETRO_POKEMINI_VERSION))
LIBRETRO_POKEMINI_LICENSE = GPL-3.0-or-later
LIBRETRO_POKEMINI_LICENSE_FILES = LICENSE

# C, no arch detection. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_POKEMINI_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_POKEMINI_VERSION) | cut -c1-7)"'

define LIBRETRO_POKEMINI_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_POKEMINI_MAKE_OPTS))
endef

define LIBRETRO_POKEMINI_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/pokemini_libretro.so,pokemini)
endef

$(eval $(generic-package))
