################################################################################
#
# libretro-dosbox-pure
#
################################################################################

LIBRETRO_DOSBOX_PURE_VERSION = 74f3206b63edddb20ee0e914a5bbbe3b11e1fa69
LIBRETRO_DOSBOX_PURE_SITE = $(call github,X7-Game,dosbox-pure,$(LIBRETRO_DOSBOX_PURE_VERSION))
LIBRETRO_DOSBOX_PURE_LICENSE = GPL-2.0-or-later
LIBRETRO_DOSBOX_PURE_LICENSE_FILES = LICENSE

# The MIPS dynrec recompiler is enabled (no DISABLE_DYNAREC): patches
# 0010-0014 make include/config.h's __mips__ branch safe for the 74K (no
# C_UNALIGNED_MEMORY so mem.h stays byte-wise, PIC calls through $t9, an
# o32 stack frame, i-cache flushes, an executable mmap'd code cache) and
# 0015 defaults the CPU core to dynamic. Measured on the console:
# 14-48% faster than the interpreter per game, deterministic output.
LIBRETRO_DOSBOX_PURE_MAKE_OPTS = \
	MAKE_CPUFLAGS=""

define LIBRETRO_DOSBOX_PURE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_DOSBOX_PURE_MAKE_OPTS))
endef

# DOSBox-pure.rmp: Select opens the menu and on-screen keyboard instead of
# L3, which the console lacks, and R2 is Esc. x7-launch copies it to
# /share/system/retroarch/remaps/DOSBox-pure/, where RetroArch reads it (the
# core's library_name is DOSBox-pure).
define LIBRETRO_DOSBOX_PURE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/dosbox_pure_libretro.so,dosbox_pure)
	$(INSTALL) -D -m 0644 $(LIBRETRO_DOSBOX_PURE_PKGDIR)/DOSBox-pure.rmp \
		$(TARGET_DIR)/usr/share/x7game/retroarch-remaps/DOSBox-pure.rmp
endef

$(eval $(generic-package))
