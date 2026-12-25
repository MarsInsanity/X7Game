################################################################################
#
# libretro-snes9x2002
#
################################################################################

# libretro's own. TreeFrogUI's fork (tzubertowski) is an older copy of it
# with button shortcuts and work for the SF2000's chip: nothing this one needs.
LIBRETRO_SNES9X2002_VERSION = 42779d0fae5da7cb66a5fef21f504a079078d91a
LIBRETRO_SNES9X2002_SITE = $(call github,libretro,snes9x2002,$(LIBRETRO_SNES9X2002_VERSION))
LIBRETRO_SNES9X2002_LICENSE = Snes9x non-commercial (n-c)
LIBRETRO_SNES9X2002_LICENSE_FILES = src/copyright.h

# Plain C. platform=unix is the makefile's C path: the ARM assembler parts are
# off. It has no GIT_VERSION.
define LIBRETRO_SNES9X2002_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile)
endef

define LIBRETRO_SNES9X2002_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/snes9x2002_libretro.so,snes9x2002)
endef

$(eval $(generic-package))
