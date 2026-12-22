################################################################################
#
# libretro-fbalpha2012-neogeo
#
################################################################################

LIBRETRO_FBALPHA2012_NEOGEO_VERSION = e5a38005c272fd976f03044d1f7cc938e10ae5f2
LIBRETRO_FBALPHA2012_NEOGEO_SITE = $(call github,X7-Game,fbalpha2012_neogeo,$(LIBRETRO_FBALPHA2012_NEOGEO_VERSION))
LIBRETRO_FBALPHA2012_NEOGEO_LICENSE = FB Alpha non-commercial, MAME non-commercial, Zlib (zlib, minizip), Public Domain (LZMA SDK), BSD-3-Clause (un7z)
LIBRETRO_FBALPHA2012_NEOGEO_LICENSE_FILES = src/license.txt src/dep/libs/zlib/zlib.h src/burner/un7z.cpp

# The old FB Alpha code type-puns heavily: add -fno-strict-aliasing (and
# -fsigned-char, already the MIPS default, to be explicit). The makefile
# has no variable for extra flags in both CFLAGS and CXXFLAGS, so CC/CXX
# are given again with them (the last CC= on the make command line wins).
# Musashi (C) is the 68000 core, zlib and 7z support are bundled, and the
# little-endian default is right. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_FBALPHA2012_NEOGEO_MAKE_OPTS = \
	CC="$(TARGET_CC) $(X7_LIBRETRO_CC_FLAGS) -fsigned-char -fno-strict-aliasing" \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS) -fsigned-char -fno-strict-aliasing -Wno-narrowing" \
	GIT_VERSION='" $(shell echo $(LIBRETRO_FBALPHA2012_NEOGEO_VERSION) | cut -c1-7)"'

# state.cpp has CRLF line ends and the repository's patches are LF
# (.gitattributes), 0002's among them: its file is made LF first.
define LIBRETRO_FBALPHA2012_NEOGEO_LF
	$(SED) 's/\r$$//' $(@D)/src/burner/state.cpp
endef
LIBRETRO_FBALPHA2012_NEOGEO_PRE_PATCH_HOOKS += LIBRETRO_FBALPHA2012_NEOGEO_LF

define LIBRETRO_FBALPHA2012_NEOGEO_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),makefile.libretro,$(LIBRETRO_FBALPHA2012_NEOGEO_MAKE_OPTS))
endef

define LIBRETRO_FBALPHA2012_NEOGEO_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/fbalpha2012_neogeo_libretro.so,fbalpha2012_neogeo)
endef

$(eval $(generic-package))
