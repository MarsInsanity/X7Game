################################################################################
#
# libretro-vaporspec
#
################################################################################

LIBRETRO_VAPORSPEC_VERSION = 11f63848a592644722ea1240b4b96785db9b009f
# git, not the GitHub tarball: the build needs the libretro-common submodule
LIBRETRO_VAPORSPEC_SITE = https://github.com/minkcv/vm.git
LIBRETRO_VAPORSPEC_SITE_METHOD = git
LIBRETRO_VAPORSPEC_GIT_SUBMODULES = YES
LIBRETRO_VAPORSPEC_LICENSE = MIT
LIBRETRO_VAPORSPEC_LICENSE_FILES = LICENSE.md

# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_VAPORSPEC_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_VAPORSPEC_VERSION) | cut -c1-7)"'

define LIBRETRO_VAPORSPEC_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/machine,Makefile.libretro,$(LIBRETRO_VAPORSPEC_MAKE_OPTS))
endef

define LIBRETRO_VAPORSPEC_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/machine/vaporspec_libretro.so,vaporspec)
endef

$(eval $(generic-package))
