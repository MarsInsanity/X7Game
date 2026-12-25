################################################################################
#
# libretro-81
#
################################################################################

LIBRETRO_81_VERSION = 23d3c04f6b0ad608a70a6a958aa2164952a35444
LIBRETRO_81_SITE = $(call github,libretro,81-libretro,$(LIBRETRO_81_VERSION))
# The ZX81 ROM is built in. Its rights are Nine Tiles', who in 2010 let the
# ZX80 and ZX81 ROMs be distributed under the GPL, version 2 or later
# (https://sinclair.wiki.zxnet.co.uk/wiki/Timeline_of_events).
LIBRETRO_81_LICENSE = GPL-3.0 (core), GPL-2.0-or-later (ZX81 ROM, Nine Tiles)
LIBRETRO_81_LICENSE_FILES = LICENSE

# src/eo.c has CRLF line ends; the patch is LF (like the rest of our files).
define LIBRETRO_81_LF
	$(SED) 's/\r$$//' $(@D)/src/eo.c
endef
LIBRETRO_81_PRE_PATCH_HOOKS += LIBRETRO_81_LF

# The core also has dK'tronics' graphics ROM built in, which nobody has let
# anybody pass on: it is taken out, with the choice that loads it.
define LIBRETRO_81_NO_DKTRONICS_ROM
	$(SED) '/bin\/ROM\/dkchr\.h/d' \
		-e '/else if ( !strcmp( filename, "dkchr\.rom" ) )/,/^  }/d' \
		$(@D)/81/zx81/snap.c
	$(SED) "s/|dK'tronics 4K Graphics ROM + 4K RAM//" $(@D)/src/libretro.cpp
	rm $(@D)/bin/ROM/dkchr.rom $(@D)/bin/ROM/dkchr.h
	$(SED) '/dkchr\.rom/d' $(@D)/build/Makefile.common
endef
LIBRETRO_81_POST_PATCH_HOOKS += LIBRETRO_81_NO_DKTRONICS_ROM

# The makefile writes src/version.c from etc/version.c.templ with
# "git rev-parse HEAD": nothing in a Buildroot source tree (and the version
# string would read past the end of it), or the hash of the X7 Game checkout
# around it. The pinned hash goes in instead.
define LIBRETRO_81_GIT_HASH
	$(SED) 's/HASH/$(LIBRETRO_81_VERSION)/' $(@D)/etc/version.c.templ
endef
LIBRETRO_81_POST_PATCH_HOOKS += LIBRETRO_81_GIT_HASH

define LIBRETRO_81_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro)
endef

define LIBRETRO_81_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/81_libretro.so,81)
endef

$(eval $(generic-package))
