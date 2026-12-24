################################################################################
#
# libretro-frodo
#
################################################################################

LIBRETRO_FRODO_VERSION = e2de1193e420f00c3eb65a1182bb31aa58fdfebb
# git, not the GitHub tarball: the build needs the Src/libretro-common submodule
LIBRETRO_FRODO_SITE = https://github.com/tzubertowski/libretro-frodo.git
LIBRETRO_FRODO_SITE_METHOD = git
LIBRETRO_FRODO_GIT_SUBMODULES = YES
LIBRETRO_FRODO_LICENSE = GPL-2.0-or-later
LIBRETRO_FRODO_LICENSE_FILES = COPYING

# C++. NOLIBCO=1: the libco path leaves ThePrefs undeclared; without it the
# emulator is stepped from retro_run(). --allow-multiple-definition: the
# bundled GUI sources define strdup/strncasecmp again (TreeFrogUI's build
# needs the same). GIT_VERSION: git describe would report the X7 Game
# checkout around output/.
LIBRETRO_FRODO_MAKE_OPTS = \
	NOLIBCO=1 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_FRODO_VERSION) | cut -c1-7)"' \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS) -Wl,--allow-multiple-definition"

define LIBRETRO_FRODO_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_FRODO_MAKE_OPTS))
endef

define LIBRETRO_FRODO_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/frodo_libretro.so,frodo)
endef

$(eval $(generic-package))
