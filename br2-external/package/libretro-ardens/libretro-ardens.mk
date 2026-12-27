################################################################################
#
# libretro-ardens
#
################################################################################

LIBRETRO_ARDENS_VERSION = dc1bd74f62cb0ae138c4c656fc18f8179efa36d2
# git, not the GitHub tarball: the CMake build needs the bundled submodule
# libraries (bitsery, miniz, yyjson)
LIBRETRO_ARDENS_SITE = https://github.com/X7-Game/Ardens.git
LIBRETRO_ARDENS_SITE_METHOD = git
LIBRETRO_ARDENS_GIT_SUBMODULES = YES
LIBRETRO_ARDENS_LICENSE = MIT
LIBRETRO_ARDENS_LICENSE_FILES = LICENSE.txt

# Our fork writes an EEPROM-only .srm for non-FX games; for FX games the core
# owns <game>.srm (atomic rename) and reports no SAVE_RAM so RetroArch cannot
# truncate it; savestates carry only modified FX sectors and rebuild the flash
# from the game file on load.

# ARDENS_LIBRETRO=ON: only the libretro target; no SDL3, desktop player,
# flashcart player, debugger or tests.
# ARDENS_SDL=OFF: no desktop SDL backend.
LIBRETRO_ARDENS_CONF_OPTS = \
	-DARDENS_LIBRETRO=ON \
	-DARDENS_SDL=OFF \
	-DARDENS_DEBUGGER=OFF \
	-DARDENS_PLAYER=OFF \
	-DARDENS_FLASHCART=OFF \
	-DARDENS_DIST=OFF \
	-DARDENS_BENCHMARK=OFF \
	-DARDENS_CYCLES=OFF

LIBRETRO_ARDENS_BUILD_OPTS = --target ardens_libretro

define LIBRETRO_ARDENS_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/ardens_libretro.so,ardens)
endef

$(eval $(cmake-package))
