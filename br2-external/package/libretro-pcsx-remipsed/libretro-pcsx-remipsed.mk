################################################################################
#
# libretro-pcsx-remipsed
#
################################################################################

LIBRETRO_PCSX_REMIPSED_VERSION = 063378cd25203cf72361a02b12228f9c30f131c1
LIBRETRO_PCSX_REMIPSED_SITE = $(call github,X7-Game,PCSX-ReMIPSed,$(LIBRETRO_PCSX_REMIPSED_VERSION))
LIBRETRO_PCSX_REMIPSED_LICENSE = GPL-2.0, MIT and GPL-2.0+ (MIPS recompiler), BSD-3-Clause (libchdr), Public Domain (LZMA SDK), BSD-3-Clause or GPL-2.0 (zstd), MIT (miniz, libretro-common)
LIBRETRO_PCSX_REMIPSED_LICENSE_FILES = COPYING deps/libchdr/LICENSE.txt deps/libchdr/deps/lzma-26.02/LICENSE

# DYNAREC=mipsrec builds PCSX4All's MIPS recompiler in, and makes the core
# pcsx_remipsed_libretro.so with PCSX4All's settings as its option
# defaults. GPU_UNAI_MIPS74K turns on the parts for the R36SX's 74K: DSP
# ASE r2 loads and PREF 30 on its 32-byte cache lines. CD read-ahead is off
# by default: on a single core its thread only takes time from the
# emulator. GIT_VERSION: git would report the X7 Game checkout around
# output/.
LIBRETRO_PCSX_REMIPSED_MAKE_OPTS = \
	ARCH=mips DYNAREC=mipsrec BUILTIN_GPU=unai GPU_UNAI_MIPS74K=1 \
	CD_READAHEAD_DEFAULT=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_PCSX_REMIPSED_VERSION) | cut -c1-7)"'

define LIBRETRO_PCSX_REMIPSED_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_PCSX_REMIPSED_MAKE_OPTS))
endef

define LIBRETRO_PCSX_REMIPSED_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/pcsx_remipsed_libretro.so,pcsx_remipsed)
endef

$(eval $(generic-package))
