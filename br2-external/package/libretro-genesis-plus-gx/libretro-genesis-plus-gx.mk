################################################################################
#
# libretro-genesis-plus-gx
#
################################################################################

LIBRETRO_GENESIS_PLUS_GX_VERSION = 51348f65738b0c75f4b8b4488fbc67645e3769af
LIBRETRO_GENESIS_PLUS_GX_SITE = $(call github,libretro,Genesis-Plus-GX,$(LIBRETRO_GENESIS_PLUS_GX_VERSION))
LIBRETRO_GENESIS_PLUS_GX_LICENSE = Genesis Plus GX non-commercial, MAME non-commercial (parts), BSD-3-Clause (libchdr, Tremor), BSD-3-Clause (libFLAC), LGPL-2.1-or-later (Nuked OPN2/OPLL, blip_buf, NTSC filter), CC0-1.0 (minimp3), Zlib (zlib), Public Domain (LZMA SDK)
LIBRETRO_GENESIS_PLUS_GX_LICENSE_FILES = LICENSE.txt core/cd_hw/libchdr/LICENSE.txt core/cd_hw/libchdr/deps/libFLAC/COPYING.Xiph core/sound/tremor/COPYING core/sound/minimp3/LICENSE.txt core/ntsc/license.txt

# libretro.c is CRLF in the repository while the patch is LF: strip the CRs
# before the patch is applied.
define LIBRETRO_GENESIS_PLUS_GX_LF
	$(SED) 's/\r$$//' $(@D)/libretro/libretro.c
endef
LIBRETRO_GENESIS_PLUS_GX_PRE_PATCH_HOOKS += LIBRETRO_GENESIS_PLUS_GX_LF

# Plain C.
#  - ENDIANNESS_DEFINES: the makefile's unix ones plus ALIGN_LONG, which it
#    adds for ARM only: the VDP renderer writes 32 bits at odd addresses,
#    which this CPU does not have (a trap to the kernel for each one)
#  - HAVE_CDROM=0: the makefile asks uname of the build machine and would add
#    reading from a real CD drive
# ALIGN_LONG avoids unaligned 32-bit VDP writes that trap on MIPS.
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_GENESIS_PLUS_GX_MAKE_OPTS = \
	ENDIANNESS_DEFINES="-DLSB_FIRST -DBYTE_ORDER=LITTLE_ENDIAN -DALIGN_LONG" \
	HAVE_CDROM=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_GENESIS_PLUS_GX_VERSION) | cut -c1-7)"'

define LIBRETRO_GENESIS_PLUS_GX_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_GENESIS_PLUS_GX_MAKE_OPTS))
endef

define LIBRETRO_GENESIS_PLUS_GX_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/genesis_plus_gx_libretro.so,genesis_plus_gx)
endef

$(eval $(generic-package))
