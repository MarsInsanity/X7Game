################################################################################
#
# libretro-dosbox-pure
#
################################################################################

LIBRETRO_DOSBOX_PURE_VERSION = e39497e7c2a32c67c26e6598dd14f6d58c384bfd
LIBRETRO_DOSBOX_PURE_SITE = $(call github,libretro,dosbox-pure,$(LIBRETRO_DOSBOX_PURE_VERSION))
LIBRETRO_DOSBOX_PURE_LICENSE = GPL-2.0-or-later
LIBRETRO_DOSBOX_PURE_LICENSE_FILES = LICENSE

# UNFINISHED: it builds, but stops with a bus error when a game is loaded:
# include/config.h defines C_UNALIGNED_MEMORY for MIPS, which this CPU does not
# have. The MIPS recompiler (risc_mipsel32.h) needs patches too.
define LIBRETRO_DOSBOX_PURE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile)
endef

define LIBRETRO_DOSBOX_PURE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/dosbox_pure_libretro.so,dosbox_pure)
endef

$(eval $(generic-package))
