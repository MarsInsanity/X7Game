################################################################################
#
# libretro-picodrive
#
################################################################################

# The author's own repository: libretro/picodrive takes its changes over with
# a delay, and these are for the 32X (SH2 recompiler, screen mixing).
LIBRETRO_PICODRIVE_VERSION = ea492ccde64acd11eb0e492001b9274d4d410d90
# git, not the GitHub tarball: the build needs the submodules (libchdr for
# CD images, emu2413 for the SMS FM sound, dr_libs for MP3 CD audio)
LIBRETRO_PICODRIVE_SITE = https://github.com/irixxxx/picodrive.git
LIBRETRO_PICODRIVE_SITE_METHOD = git
LIBRETRO_PICODRIVE_GIT_SUBMODULES = YES
LIBRETRO_PICODRIVE_LICENSE = PicoDrive non-commercial, MAME non-commercial (SH2 core), BSD-3-Clause (libchdr), MIT (emu2413), Zlib (zlib), BSD-3-Clause (Tremor), Unlicense or MIT-0 (dr_libs), Public Domain (LZMA SDK), BSD-3-Clause or GPL-2.0-only (zstd)
LIBRETRO_PICODRIVE_LICENSE_FILES = COPYING pico/cd/libchdr/LICENSE.txt pico/sound/emu2413/LICENSE zlib/README platform/common/tremor/COPYING platform/common/dr_libs/LICENSE pico/cd/libchdr/deps/lzma-24.05/LICENSE pico/cd/libchdr/deps/zstd-1.5.6/LICENSE pico/cd/libchdr/deps/zstd-1.5.6/COPYING

# These files are CRLF in the repository while our patches are LF: strip the
# CRs before the patches are applied.
define LIBRETRO_PICODRIVE_LF
	$(SED) 's/\r$$//' $(addprefix $(@D)/pico/,cart.c memory.c pico_int.h state.c videoport.c)
endef
LIBRETRO_PICODRIVE_PRE_PATCH_HOOKS += LIBRETRO_PICODRIVE_LF

# ARCH=mipsel (upstream would ask "$(CC) -dumpmachine", same answer, but
# be explicit): the C 68000 (FAME) and Z80 (CZ80) cores and the SH2
# recompiler, which includes cpu/drc/emit_mips.c for __mips__. The ARM asm
# parts and Cyclone/DrZ80 are only used for ARCH=arm.
# PLATFORM_TREMOR=1: the bundled Vorbis decoder, instead of linking
# libvorbis whenever its headers happen to be in staging.
# GIT_REVISION: git would report the X7 Game checkout around output/.
LIBRETRO_PICODRIVE_MAKE_OPTS = \
	ARCH=mipsel \
	use_fame=1 \
	use_cz80=1 \
	use_sh2drc=1 \
	PLATFORM_TREMOR=1 \
	GIT_REVISION=-$(shell echo $(LIBRETRO_PICODRIVE_VERSION) | cut -c1-7)

define LIBRETRO_PICODRIVE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_PICODRIVE_MAKE_OPTS))
endef

define LIBRETRO_PICODRIVE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/picodrive_libretro.so,picodrive)
endef

$(eval $(generic-package))
