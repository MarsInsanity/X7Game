################################################################################
#
# libretro-dosbox-pure
#
################################################################################

LIBRETRO_DOSBOX_PURE_VERSION = e39497e7c2a32c67c26e6598dd14f6d58c384bfd
LIBRETRO_DOSBOX_PURE_SITE = $(call github,libretro,dosbox-pure,$(LIBRETRO_DOSBOX_PURE_VERSION))
LIBRETRO_DOSBOX_PURE_LICENSE = GPL-2.0-or-later
LIBRETRO_DOSBOX_PURE_LICENSE_FILES = LICENSE

# DISABLE_DYNAREC: include/config.h turns on the MIPS recompiler and defines
# C_UNALIGNED_MEMORY for __mips__, so include/mem.h reads and writes 16 and 32
# bits in one load or store, also at odd addresses; this CPU traps on those.
# Without the define mem.h uses its byte-wise versions and the core runs in
# the interpreter. The MIPS recompiler also needs patches before it can run
# here (see src/cpu/core_dynrec/risc_mipsel32.h).
LIBRETRO_DOSBOX_PURE_MAKE_OPTS = \
	MAKE_CPUFLAGS="-DDISABLE_DYNAREC=1"

define LIBRETRO_DOSBOX_PURE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_DOSBOX_PURE_MAKE_OPTS))
endef

# DOSBox-pure.rmp: Select opens the menu and on-screen keyboard instead of
# L3, which the console lacks, and R2 is Esc. RetroArch reads it from
# /share/system/retroarch/remaps/DOSBox-pure/DOSBox-pure.rmp (the core's
# library_name is DOSBox-pure); x7-launch has to copy this default there.
define LIBRETRO_DOSBOX_PURE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/dosbox_pure_libretro.so,dosbox_pure)
	$(INSTALL) -D -m 0644 $(LIBRETRO_DOSBOX_PURE_PKGDIR)/DOSBox-pure.rmp \
		$(TARGET_DIR)/usr/share/x7game/remaps/DOSBox-pure/DOSBox-pure.rmp
endef

$(eval $(generic-package))
