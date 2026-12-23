################################################################################
#
# libretro-jaxe
#
################################################################################

LIBRETRO_JAXE_VERSION = c767afd785e01a15bcd575a2d93b737add82b675
# git, not the GitHub tarball: the build needs the libretro-common submodule
LIBRETRO_JAXE_SITE = https://github.com/kurtjd/jaxe.git
LIBRETRO_JAXE_SITE_METHOD = git
LIBRETRO_JAXE_GIT_SUBMODULES = YES
LIBRETRO_JAXE_LICENSE = MIT, Bitstream Vera-based font licence (fonts/dbgfont.ttf)
LIBRETRO_JAXE_LICENSE_FILES = LICENSE fonts/license.txt

# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_JAXE_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_JAXE_VERSION) | cut -c1-7)"'

define LIBRETRO_JAXE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_JAXE_MAKE_OPTS))
endef

define LIBRETRO_JAXE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/jaxe_libretro.so,jaxe)
endef

$(eval $(generic-package))
