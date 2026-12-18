################################################################################
#
# libretro-picante8
#
################################################################################

LIBRETRO_PICANTE8_VERSION = 86236842fd65500544fba0cf705ca35a379604d3
LIBRETRO_PICANTE8_SITE = $(call github,MustardOS,picante8,$(LIBRETRO_PICANTE8_VERSION))
LIBRETRO_PICANTE8_LICENSE = GPL-3.0, MIT (Lua, Eris)
LIBRETRO_PICANTE8_LICENSE_FILES = LICENSE src/lua/lua.h src/lua/eris.c

# C++14 and its own Lua; the libretro makefile is at the top. GIT_VERSION:
# git would describe the X7 Game checkout around output/ (the makefile
# puts the quotes around it itself).
LIBRETRO_PICANTE8_MAKE_OPTS = \
	GIT_VERSION=$(shell echo $(LIBRETRO_PICANTE8_VERSION) | cut -c1-7)

define LIBRETRO_PICANTE8_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_PICANTE8_MAKE_OPTS))
endef

define LIBRETRO_PICANTE8_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/picante8_libretro.so,picante8)
endef

$(eval $(generic-package))
