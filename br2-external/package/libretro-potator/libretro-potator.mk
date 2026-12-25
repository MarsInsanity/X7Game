################################################################################
#
# libretro-potator
#
################################################################################

LIBRETRO_POTATOR_VERSION = 227c5f6f3ce74d32e9002ce24c1420288559a860
LIBRETRO_POTATOR_SITE = $(call github,libretro,potator,$(LIBRETRO_POTATOR_VERSION))
# the 65C02 (common/m6502) is Marat Fayzullin's: no commercial distribution
LIBRETRO_POTATOR_LICENSE = Unlicense, M65C02 non-commercial (common/m6502)
LIBRETRO_POTATOR_LICENSE_FILES = LICENSE common/m6502/m6502.c

# C only; the libretro makefile is in platform/libretro. GIT_VERSION: git
# would report the X7 Game checkout around output/.
LIBRETRO_POTATOR_MAKE_OPTS = GIT_VERSION='" $(shell echo $(LIBRETRO_POTATOR_VERSION) | cut -c1-7)"'

define LIBRETRO_POTATOR_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platform/libretro,Makefile,$(LIBRETRO_POTATOR_MAKE_OPTS))
endef

define LIBRETRO_POTATOR_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platform/libretro/potator_libretro.so,potator)
endef

$(eval $(generic-package))
