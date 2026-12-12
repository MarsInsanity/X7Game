################################################################################
#
# libretro-vecx
#
################################################################################

LIBRETRO_VECX_VERSION = dccff5402a16d1ea7c112095a8e42632bf149506
LIBRETRO_VECX_SITE = $(call github,libretro,libretro-vecx,$(LIBRETRO_VECX_VERSION))
LIBRETRO_VECX_LICENSE = GPL-3.0
LIBRETRO_VECX_LICENSE_FILES = LICENSE.md

# C. HAS_GPU=0: the software renderer (the makefile links OpenGL
# otherwise; the console has none). GIT_VERSION: git would report the
# X7 Game checkout around output/.
LIBRETRO_VECX_MAKE_OPTS = \
	HAS_GPU=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_VECX_VERSION) | cut -c1-7)"'

define LIBRETRO_VECX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_VECX_MAKE_OPTS))
endef

define LIBRETRO_VECX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/vecx_libretro.so,vecx)
endef

$(eval $(generic-package))
