################################################################################
#
# libretro-freechaf
#
################################################################################

LIBRETRO_FREECHAF_VERSION = 76c7a84f1f7e80f3e6f2bba96fe100cb24e99124
# git, not the GitHub tarball: the build needs the libretro-common submodule
LIBRETRO_FREECHAF_SITE = https://github.com/libretro/FreeChaF.git
LIBRETRO_FREECHAF_SITE_METHOD = git
LIBRETRO_FREECHAF_GIT_SUBMODULES = YES
LIBRETRO_FREECHAF_LICENSE = GPL-3.0+, MIT (libretro-common)
LIBRETRO_FREECHAF_LICENSE_FILES = LICENSE

# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_FREECHAF_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_FREECHAF_VERSION) | cut -c1-7)"'

define LIBRETRO_FREECHAF_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_FREECHAF_MAKE_OPTS))
endef

define LIBRETRO_FREECHAF_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/freechaf_libretro.so,freechaf)
endef

$(eval $(generic-package))
