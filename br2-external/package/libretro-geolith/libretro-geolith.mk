################################################################################
#
# libretro-geolith
#
################################################################################

LIBRETRO_GEOLITH_VERSION = b165a0dfbfcb3b048f6da3f61cbeab2cc57f9a43
LIBRETRO_GEOLITH_SITE = $(call github,libretro,geolith-libretro,$(LIBRETRO_GEOLITH_VERSION))
LIBRETRO_GEOLITH_LICENSE = BSD-3-Clause, MIT (Jolly Good Z80, miniz, Musashi, libretro-common), BSD-3-Clause (Speex Resampler, YMFM-C, libchdr), Public Domain (LZMA SDK), BSD-3-Clause or GPL-2.0 (zstd)
LIBRETRO_GEOLITH_LICENSE_FILES = LICENSE src/z80/LICENSE deps/miniz/LICENSE src/m68k/readme.txt deps/speex/COPYING deps/zstd/LICENSE deps/zstd/COPYING deps/lzma/src/LzmaDec.c
# -lz (libchdr's zlib CHD hunks); the Config.in selects the package
LIBRETRO_GEOLITH_DEPENDENCIES = zlib

# C. The makefile is in libretro/ and takes ../ as the core. GIT_VERSION:
# the makefile would ask git (the package folder is not a checkout).
LIBRETRO_GEOLITH_MAKE_OPTS = \
	GIT_VERSION='" $(shell echo $(LIBRETRO_GEOLITH_VERSION) | cut -c1-7)"'

define LIBRETRO_GEOLITH_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/libretro,Makefile,$(LIBRETRO_GEOLITH_MAKE_OPTS))
endef

define LIBRETRO_GEOLITH_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/libretro/geolith_libretro.so,geolith)
endef

$(eval $(generic-package))
