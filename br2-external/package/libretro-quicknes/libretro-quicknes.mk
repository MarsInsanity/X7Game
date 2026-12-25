################################################################################
#
# libretro-quicknes
#
################################################################################

LIBRETRO_QUICKNES_VERSION = 26bb785c9deddb66a17717b21bb4e328f03ade32
LIBRETRO_QUICKNES_SITE = $(call github,libretro,QuickNES_Core,$(LIBRETRO_QUICKNES_VERSION))
LIBRETRO_QUICKNES_LICENSE = GPL-2.0, LGPL-2.1-or-later (nes_emu)
LIBRETRO_QUICKNES_LICENSE_FILES = LICENSE

# C++. NO_UNALIGNED_ACCESS: the picture code writes four pixels at once,
# also at odd addresses; without it that is a plain 32-bit store, which this
# CPU does not have (a trap to the kernel for each one). The makefile has it
# only for its own MIPS targets, and no variable for extra flags, so CXX is
# given again with it (the last CXX= on the make command line wins).
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_QUICKNES_MAKE_OPTS = \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS) -DNO_UNALIGNED_ACCESS" \
	GIT_VERSION='" $(shell echo $(LIBRETRO_QUICKNES_VERSION) | cut -c1-7)"'

define LIBRETRO_QUICKNES_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_QUICKNES_MAKE_OPTS))
endef

define LIBRETRO_QUICKNES_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/quicknes_libretro.so,quicknes)
endef

$(eval $(generic-package))
