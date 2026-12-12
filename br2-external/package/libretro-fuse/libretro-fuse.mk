################################################################################
#
# libretro-fuse
#
################################################################################

LIBRETRO_FUSE_VERSION = 17dc5532aa29448a764a922a1b99f57d5e308dde
LIBRETRO_FUSE_SITE = $(call github,libretro,fuse-libretro,$(LIBRETRO_FUSE_VERSION))
LIBRETRO_FUSE_LICENSE = GPL-3.0-or-later (libretro port), GPL-2.0-or-later (Fuse, libspectrum), Zlib (zlib), bzip2-1.0.6 (bzip2)
LIBRETRO_FUSE_LICENSE_FILES = LICENSE fuse/COPYING libspectrum/COPYING

# C; zlib and bzip2 are the bundled copies. GIT_VERSION: git would
# report the X7 Game checkout around output/.
LIBRETRO_FUSE_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_FUSE_VERSION) | cut -c1-7)"'

define LIBRETRO_FUSE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_FUSE_MAKE_OPTS))
endef

define LIBRETRO_FUSE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/fuse_libretro.so,fuse)
endef

$(eval $(generic-package))
