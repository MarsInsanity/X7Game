################################################################################
#
# libretro-pokket
#
################################################################################

LIBRETRO_POKKET_VERSION = f21a4960cb3f24571928616b674697af99e49868
LIBRETRO_POKKET_SITE = $(call github,mentalfoundry,Pokket,$(LIBRETRO_POKKET_VERSION))
LIBRETRO_POKKET_LICENSE = GPL-3.0 (frontend), MIT (core)
LIBRETRO_POKKET_LICENSE_FILES = LICENSE core/LICENSE

# frontends/libretro/CMakeLists.txt fetches libretro-common with
# FetchContent at configure time. Buildroot downloads that commit too, so
# nothing is fetched from the network while building.
LIBRETRO_POKKET_LIBRETRO_COMMON_VERSION = 88252880232fb8488296dc0cd4c57d6fb8159b3d
LIBRETRO_POKKET_EXTRA_DOWNLOADS = \
	$(call github,libretro,libretro-common,$(LIBRETRO_POKKET_LIBRETRO_COMMON_VERSION)).tar.gz

define LIBRETRO_POKKET_EXTRACT_LIBRETRO_COMMON
	mkdir -p $(@D)/libretro-common
	tar -xzf $(DL_DIR)/libretro-pokket/$(LIBRETRO_POKKET_LIBRETRO_COMMON_VERSION).tar.gz \
		--strip-components=1 -C $(@D)/libretro-common
endef
LIBRETRO_POKKET_POST_EXTRACT_HOOKS += LIBRETRO_POKKET_EXTRACT_LIBRETRO_COMMON

# PSEMU_BUILD_DESKTOP=OFF, PSEMU_BUILD_TESTS=OFF: no SDL2 desktop frontend
# or test programs on the console.
LIBRETRO_POKKET_CONF_OPTS = \
	-DPSEMU_BUILD_LIBRETRO=ON \
	-DPSEMU_BUILD_DESKTOP=OFF \
	-DPSEMU_BUILD_TESTS=OFF \
	-DFETCHCONTENT_SOURCE_DIR_LIBRETRO-COMMON=$(@D)/libretro-common

LIBRETRO_POKKET_BUILD_OPTS = --target pokket_libretro

define LIBRETRO_POKKET_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/pokket_libretro.so,pokket)
endef

$(eval $(cmake-package))
