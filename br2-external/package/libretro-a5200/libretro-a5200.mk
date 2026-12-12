################################################################################
#
# libretro-a5200
#
################################################################################

LIBRETRO_A5200_VERSION = 40c6f2f1ad4a3145b328d5baaf010fae6c7e752b
LIBRETRO_A5200_SITE = $(call github,libretro,a5200,$(LIBRETRO_A5200_VERSION))
LIBRETRO_A5200_LICENSE = GPL-2.0
LIBRETRO_A5200_LICENSE_FILES = License.txt

# C, no arch detection. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_A5200_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_A5200_VERSION) | cut -c1-7)"'

define LIBRETRO_A5200_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_A5200_MAKE_OPTS))
endef

define LIBRETRO_A5200_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/a5200_libretro.so,a5200)
endef

$(eval $(generic-package))
