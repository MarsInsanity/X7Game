################################################################################
#
# libretro-pcsx-rearmed
#
################################################################################

LIBRETRO_PCSX_REARMED_VERSION = e18c57469424764a191275868fa292da5899cb42
# git, not the GitHub tarball: the build needs the submodule frontend/libpicofe
LIBRETRO_PCSX_REARMED_SITE = https://github.com/libretro/pcsx_rearmed.git
LIBRETRO_PCSX_REARMED_SITE_METHOD = git
LIBRETRO_PCSX_REARMED_GIT_SUBMODULES = YES
LIBRETRO_PCSX_REARMED_LICENSE = GPL-2.0-or-later, LGPL-2.1 (lightrec), LGPL-3.0-or-later (GNU lightning), BSD-3-Clause (libchdr), MIT (miniz, libretro-common), Public Domain (LZMA SDK), BSD-3-Clause or GPL-2.0 (zstd)
LIBRETRO_PCSX_REARMED_LICENSE_FILES = COPYING deps/lightrec/COPYING deps/lightning/COPYING.LESSER deps/libchdr/LICENSE.txt deps/libchdr/deps/lzma-26.02/LICENSE deps/libchdr/deps/miniz-3.1.2/miniz.c deps/libretro-common/file/file_path.c

# C and C++. ARCH=mips: the MIPS host code, and no "uname"/"cc -dumpmachine"
# guess. DYNAREC=lightrec: the portable recompiler (there is no ari64
# backend for MIPS). BUILTIN_GPU=unai: the software GPU for weak CPUs.
# HAVE_NEON=0: there is no NEON on MIPS; the makefile only looks at it for
# ARM, given to be explicit. GIT_VERSION: the makefile would ask git (the
# package folder is not a checkout). Patches: the two GNU lightning MIPS
# fixes, see 0001.
LIBRETRO_PCSX_REARMED_MAKE_OPTS = \
	ARCH=mips DYNAREC=lightrec BUILTIN_GPU=unai HAVE_NEON=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_PCSX_REARMED_VERSION) | cut -c1-7)"'

define LIBRETRO_PCSX_REARMED_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_PCSX_REARMED_MAKE_OPTS))
endef

define LIBRETRO_PCSX_REARMED_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/pcsx_rearmed_libretro.so,pcsx_rearmed)
endef

$(eval $(generic-package))
