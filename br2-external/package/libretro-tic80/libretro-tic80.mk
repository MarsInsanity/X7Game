################################################################################
#
# libretro-tic80
#
################################################################################

LIBRETRO_TIC80_VERSION = 3f80fb39cdb07e1d4d71ec631edae0b6dc94dd21
# git, not the GitHub tarball: the CMake build compiles the vendor/ submodules
LIBRETRO_TIC80_SITE = https://github.com/nesbox/TIC-80.git
LIBRETRO_TIC80_SITE_METHOD = git
LIBRETRO_TIC80_GIT_SUBMODULES = YES
LIBRETRO_TIC80_LICENSE = MIT (TIC-80), see THIRD_PARTY_LICENSES.md for the bundled libraries
LIBRETRO_TIC80_LICENSE_FILES = LICENSE THIRD_PARTY_LICENSES.md
# The .tic chunk reader casts odd-address pointers to a 32-bit bitfield,
# which is a Bus error on this CPU; copy each chunk header first.
define LIBRETRO_TIC80_FIXES
	$(SED) 's/const Chunk\* chunk = (Chunk\*)ptr;/Chunk header; memcpy(\&header, ptr, sizeof(header)); const Chunk* chunk = \&header;/' \
		$(@D)/src/cart.c
	# QuickJS enables CONFIG_ATOMICS, which needs 64-bit atomics this CPU
	# does not have (and libatomic in the image); no cart uses Atomics.
	$(SED) '/^#define CONFIG_ATOMICS$$/d' $(@D)/vendor/quickjs/quickjs.c
	# Save states hold only the persistent RAM (the .srm already does), so
	# they would restart a running cart: report no save states instead.
	$(SED) 's/return TIC_PERSISTENT_SIZE \* sizeof(u32);/return 0;/' \
		$(@D)/src/system/libretro/tic80_libretro.c
	$(SED) '/^RETRO_API bool retro_serialize(void\* data, size_t size)/,/^}/ s/^    TIC_UNUSED(size);$$/    TIC_UNUSED(size);\n    return false;/' \
		$(@D)/src/system/libretro/tic80_libretro.c
	$(SED) '/^RETRO_API bool retro_unserialize(/,/^}/ s/^    if(state == NULL/    return false;\n    if(state == NULL/' \
		$(@D)/src/system/libretro/tic80_libretro.c
endef
LIBRETRO_TIC80_POST_PATCH_HOOKS += LIBRETRO_TIC80_FIXES

# TIC80_FFT_UNSUPPORTED: the FFT/VQT spectrogram uses double-precision math,
# which the 74Kc FPU does not do in hardware; TreeFrogUI disables it too.
# BUILD_LIBRETRO=ON: only the libretro core; no SDL, Sokol, desktop player,
# editors, SURF browser or tools.
# BUILD_WITH_LUA=ON: Lua is the default cart language. The other script
# languages are enabled so carts written in them work too.
LIBRETRO_TIC80_CONF_OPTS = \
	-DBUILD_LIBRETRO=ON \
	-DBUILD_SDL=OFF \
	-DBUILD_SOKOL=OFF \
	-DBUILD_PLAYER=OFF \
	-DBUILD_EDITORS=OFF \
	-DBUILD_SURF=OFF \
	-DBUILD_TOOLS=OFF \
	-DBUILD_PRO=OFF \
	-DBUILD_WITH_LUA=ON \
	-DBUILD_WITH_MOON=ON \
	-DBUILD_WITH_FENNEL=ON \
	-DBUILD_WITH_JS=ON \
	-DBUILD_WITH_WREN=ON \
	-DBUILD_WITH_SQUIRREL=ON \
	-DCMAKE_C_FLAGS="$(TARGET_CFLAGS) -DTIC80_FFT_UNSUPPORTED" \
	-DCMAKE_CXX_FLAGS="$(TARGET_CXXFLAGS) -DTIC80_FFT_UNSUPPORTED"

LIBRETRO_TIC80_BUILD_OPTS = --target tic80_libretro

define LIBRETRO_TIC80_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/bin/tic80_libretro.so,tic80)
	$(INSTALL) -D -m 0644 $(LIBRETRO_TIC80_PKGDIR)/TIC-80.rmp \
		$(TARGET_DIR)/usr/share/x7game/retroarch-remaps/TIC-80.rmp
endef

$(eval $(cmake-package))
