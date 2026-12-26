################################################################################
#
# pcsx4all
#
# X7 Game's fork of gameblabla's PCSX4ALL for the RG350, with the X7 Game
# port in src/port/r36sx (Makefile.r36sx).
#
################################################################################

PCSX4ALL_VERSION = bf6d7bc1db24e62cf54d60e67eaa64e5f1866a5a
PCSX4ALL_SITE = $(call github,X7-Game,PCSX4ALL,$(PCSX4ALL_VERSION))
# pcsx4all: GPL-2.0+ file headers (COPYING holds the GPLv3 text); the MIPS
# dynarec is MIT, minizip Zlib, libchdr BSD-3-Clause, the LZMA SDK public
# domain
PCSX4ALL_LICENSE = GPL-2.0+, MIT (MIPS dynarec), Zlib (minizip), BSD-3-Clause (libchdr), Public Domain (LZMA SDK)
PCSX4ALL_LICENSE_FILES = COPYING src/external_lib/LICENSE.minizip src/libchdr/LICENSE.txt
PCSX4ALL_DEPENDENCIES = alsa-lib zlib

# Makefile.r36sx sets its own CFLAGS (MIPS32r2, -mtune=74kc, the GCC 14
# relaxations); only the cross compilers and the optimisation come from
# here: -O3 (the SF3000 build of the same emulator uses -Ofast); the GPU
# renderer and the GTE gain most from it
define PCSX4ALL_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) -f Makefile.r36sx \
		CC="$(TARGET_CC)" CXX="$(TARGET_CXX)" OPT="-O3"
endef

define PCSX4ALL_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/pcsx4all $(TARGET_DIR)/usr/bin/pcsx4all
endef

$(eval $(generic-package))
