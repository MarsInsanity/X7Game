################################################################################
#
# libretro-cap32
#
################################################################################

LIBRETRO_CAP32_VERSION = 53ad3c3757fb8a7db1e77188248414be21ae20a0
LIBRETRO_CAP32_SITE = $(call github,libretro,libretro-cap32,$(LIBRETRO_CAP32_VERSION))
LIBRETRO_CAP32_LICENSE = GPL-2.0-or-later
LIBRETRO_CAP32_LICENSE_FILES = cap32/COPYING.txt

# crtc.c is CRLF in the repository while the patch is LF: strip the CRs
# before the patch is applied.
define LIBRETRO_CAP32_LF
	$(SED) 's/\r$$//' $(@D)/cap32/crtc.c
endef
LIBRETRO_CAP32_PRE_PATCH_HOOKS += LIBRETRO_CAP32_LF

# C, no arch detection. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_CAP32_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_CAP32_VERSION) | cut -c1-7)"'

define LIBRETRO_CAP32_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_CAP32_MAKE_OPTS))
endef

define LIBRETRO_CAP32_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/cap32_libretro.so,cap32)
endef

$(eval $(generic-package))
