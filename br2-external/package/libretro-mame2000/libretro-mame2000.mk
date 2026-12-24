################################################################################
#
# libretro-mame2000
#
################################################################################

LIBRETRO_MAME2000_VERSION = 181b42e5da0d2f0c7a2e59244f23633ed594de2e
LIBRETRO_MAME2000_SITE = $(call github,libretro,mame2000-libretro,$(LIBRETRO_MAME2000_VERSION))
LIBRETRO_MAME2000_LICENSE = MAME non-commercial, Zlib (zlib)
LIBRETRO_MAME2000_LICENSE_FILES = readme.txt

# C. platform=unix takes every CPU but ARM for x86 (IS_X86, which only
# redefines "asm"); none of the assembler cores is built. USE_CYCLONE and
# USE_DRZ80 are ARM assembly only (readme.md): on MIPS the C 68000 and Z80
# cores are used. GIT_VERSION: the makefile would ask git (the package
# folder is not a checkout, so it would say unknown) and the version string
# would then be only the build date.
LIBRETRO_MAME2000_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_MAME2000_VERSION) | cut -c1-7)"'

define LIBRETRO_MAME2000_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_MAME2000_MAKE_OPTS))
endef

define LIBRETRO_MAME2000_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/mame2000_libretro.so,mame2000)
endef

$(eval $(generic-package))
