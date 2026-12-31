################################################################################
#
# libretro-picodrive
#
################################################################################

# X7 Game's fork of libretro/picodrive (github.com/X7-Game/picodrive): the
# author's newest changes plus the 32X recompiler work that makes 32X games
# about 1.5 times as fast on this console (see the fork's readme). The fork
# already contains what patches 0001-0003 used to carry (the Pico save-state
# pointer fix, cheat codes, CD images from their path), so no patches remain.
LIBRETRO_PICODRIVE_VERSION = 95aeca8a0e7550710e5fb739659929b279cb99ed
# git, not the GitHub tarball: the build needs the submodules (libchdr for
# CD images, emu2413 for the SMS FM sound, dr_libs for MP3 CD audio)
LIBRETRO_PICODRIVE_SITE = https://github.com/X7-Game/picodrive.git
LIBRETRO_PICODRIVE_SITE_METHOD = git
LIBRETRO_PICODRIVE_GIT_SUBMODULES = YES
LIBRETRO_PICODRIVE_LICENSE = PicoDrive non-commercial, MAME non-commercial (SH2 core), BSD-3-Clause (libchdr), MIT (emu2413), Zlib (zlib), BSD-3-Clause (Tremor), Unlicense or MIT-0 (dr_libs), Public Domain (LZMA SDK), BSD-3-Clause or GPL-2.0-only (zstd)
LIBRETRO_PICODRIVE_LICENSE_FILES = COPYING pico/cd/libchdr/LICENSE.txt pico/sound/emu2413/LICENSE zlib/README platform/common/tremor/COPYING platform/common/dr_libs/LICENSE pico/cd/libchdr/deps/lzma-24.05/LICENSE pico/cd/libchdr/deps/zstd-1.5.6/LICENSE pico/cd/libchdr/deps/zstd-1.5.6/COPYING

# ARCH=mipsel (upstream would ask "$(CC) -dumpmachine", same answer, but
# be explicit): the C 68000 (FAME) and Z80 (CZ80) cores and the SH2
# recompiler, which includes cpu/drc/emit_mips.c for __mips__. The ARM asm
# parts and Cyclone/DrZ80 are only used for ARCH=arm.
# PLATFORM_TREMOR=1: the bundled Vorbis decoder, instead of linking
# libvorbis whenever its headers happen to be in staging.
# GIT_REVISION: git would report the X7 Game checkout around output/.
# CC/CXX repeat what X7_LIBRETRO_MAKE already passes, plus -mdspr2
# (DSP ASE rev 2, which the 74Kc has: the fork's DSP paths are compiled
# only under __mips_dsp) and -DMIPS_PREF30 (prefetch hint for the 32-byte
# cache lines). They come last on the make command line, so they win over
# the macro's own CC/CXX. LDFLAGS is deliberately not passed: the makefile
# appends -shared -fPIC -Wl,--gc-sections to it, and a command-line
# LDFLAGS would suppress those appends.
LIBRETRO_PICODRIVE_MAKE_OPTS = \
	ARCH=mipsel \
	use_fame=1 \
	use_cz80=1 \
	use_sh2drc=1 \
	PLATFORM_TREMOR=1 \
	GIT_REVISION=-$(shell echo $(LIBRETRO_PICODRIVE_VERSION) | cut -c1-7) \
	CC="$(TARGET_CC) $(X7_LIBRETRO_CC_FLAGS) -mdspr2 -DMIPS_PREF30" \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS) -mdspr2 -DMIPS_PREF30"

define LIBRETRO_PICODRIVE_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_PICODRIVE_MAKE_OPTS))
endef

define LIBRETRO_PICODRIVE_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/picodrive_libretro.so,picodrive)
endef

$(eval $(generic-package))
