################################################################################
#
# libretro-crocods
#
################################################################################

LIBRETRO_CROCODS_VERSION = a9c63b29443715ae2add392010fca4eae7f93e67
LIBRETRO_CROCODS_SITE = $(call github,libretro,libretro-crocods,$(LIBRETRO_CROCODS_VERSION))
LIBRETRO_CROCODS_LICENSE = MIT
LIBRETRO_CROCODS_LICENSE_FILES = LICENSE

# GIT_VERSION: git in the Buildroot source tree would report the X7 Game
# checkout around output/; give the pinned commit's short hash by hand.
LIBRETRO_CROCODS_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_CROCODS_VERSION) | cut -c1-7)"'

define LIBRETRO_CROCODS_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_CROCODS_MAKE_OPTS))
endef

define LIBRETRO_CROCODS_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/crocods_libretro.so,crocods)
endef

$(eval $(generic-package))
