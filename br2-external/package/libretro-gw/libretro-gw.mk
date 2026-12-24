################################################################################
#
# libretro-gw
#
################################################################################

LIBRETRO_GW_VERSION = 864cffd1a73acfecc79c9e9daec9f45d71b44efd
LIBRETRO_GW_SITE = $(call github,libretro,gw-libretro,$(LIBRETRO_GW_VERSION))
LIBRETRO_GW_LICENSE = Zlib, MIT (Lua), bzip2-1.0.6 (bzip2), Public Domain (stb_image)
LIBRETRO_GW_LICENSE_FILES = LICENSE bzip2/LICENSE gwlua/LICENSE retroluxury/LICENSE

LIBRETRO_GW_MAKE_OPTS =

define LIBRETRO_GW_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_GW_MAKE_OPTS))
endef

define LIBRETRO_GW_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/gw_libretro.so,gw)
endef

$(eval $(generic-package))
