################################################################################
#
# libretro-ardens
#
################################################################################

LIBRETRO_ARDENS_VERSION = 5653e15d75e61ce748699bd8f3283deac52c829f
# git, not the GitHub tarball: the CMake build needs the bundled submodule
# libraries (bitsery, miniz, yyjson)
LIBRETRO_ARDENS_SITE = https://github.com/tiberiusbrown/Ardens.git
LIBRETRO_ARDENS_SITE_METHOD = git
LIBRETRO_ARDENS_GIT_SUBMODULES = YES
LIBRETRO_ARDENS_LICENSE = MIT
LIBRETRO_ARDENS_LICENSE_FILES = LICENSE.txt

# 0001-compact-saves.patch: EEPROM-only .srm for non-FX games; for FX games
# the core owns <game>.srm (atomic rename) and reports no SAVE_RAM so
# RetroArch cannot truncate it; savestates carry only modified FX sectors
# and rebuild the flash from the game file on load.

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
