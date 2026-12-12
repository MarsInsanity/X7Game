################################################################################
#
# libretro-gearcoleco
#
################################################################################

LIBRETRO_GEARCOLECO_VERSION = c6412a616329fbf01cc5229d7f88db0a04993bb6
LIBRETRO_GEARCOLECO_SITE = $(call github,drhelius,Gearcoleco,$(LIBRETRO_GEARCOLECO_VERSION))
LIBRETRO_GEARCOLECO_LICENSE = GPL-3.0
LIBRETRO_GEARCOLECO_LICENSE_FILES = LICENSE

# C++; the libretro makefile is in platforms/libretro. GIT_VERSION: git
# would describe the X7 Game checkout around output/ (the makefile puts
# the quotes around it itself).
LIBRETRO_GEARCOLECO_MAKE_OPTS = \
	GIT_VERSION=$(shell echo $(LIBRETRO_GEARCOLECO_VERSION) | cut -c1-7)

define LIBRETRO_GEARCOLECO_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platforms/libretro,Makefile,$(LIBRETRO_GEARCOLECO_MAKE_OPTS))
endef

define LIBRETRO_GEARCOLECO_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platforms/libretro/gearcoleco_libretro.so,gearcoleco)
endef

$(eval $(generic-package))
