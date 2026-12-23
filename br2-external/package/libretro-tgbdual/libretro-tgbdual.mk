################################################################################
#
# libretro-tgbdual
#
################################################################################

LIBRETRO_TGBDUAL_VERSION = 0392c9c469e653205e471114c7949c07c83bfce9
LIBRETRO_TGBDUAL_SITE = $(call github,libretro,tgbdual-libretro,$(LIBRETRO_TGBDUAL_VERSION))
LIBRETRO_TGBDUAL_LICENSE = GPL-2.0-or-later
LIBRETRO_TGBDUAL_LICENSE_FILES = docs/COPYING-2.0.txt

# C++, no arch detection. GIT_VERSION: git would report the X7 Game checkout
# around output/.
LIBRETRO_TGBDUAL_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_TGBDUAL_VERSION) | cut -c1-7)"'

define LIBRETRO_TGBDUAL_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_TGBDUAL_MAKE_OPTS))
endef

define LIBRETRO_TGBDUAL_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/tgbdual_libretro.so,tgbdual)
endef

$(eval $(generic-package))
