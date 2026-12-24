################################################################################
#
# libretro-mgba
#
################################################################################

LIBRETRO_MGBA_VERSION = 0756cfb071bf1031b60777cfa02efa360a015c32
LIBRETRO_MGBA_SITE = $(call github,libretro,mgba,$(LIBRETRO_MGBA_VERSION))
LIBRETRO_MGBA_LICENSE = MPL-2.0, BSD-3-Clause (inih)
LIBRETRO_MGBA_LICENSE_FILES = LICENSE src/third-party/inih/LICENSE.txt

# This source has no libretro makefile any more, only cmake. Only the core is
# built: no library, no frontends, and none of the libraries they would use.
# BUILD_LTO=OFF: link-time optimisation objects do not link here. The patch
# fixes a Bus error on save states from the odd-offset unlCartFlags field
# without slowing down the CPU's aligned LOAD_*/STORE_* accesses.
# The GIT_*
# values: version.cmake would ask git about the X7 Game checkout around
# output/.
LIBRETRO_MGBA_CONF_OPTS = \
	-DBUILD_LIBRETRO=ON \
	-DSKIP_LIBRARY=ON \
	-DBUILD_QT=OFF \
	-DBUILD_SDL=OFF \
	-DDISABLE_DEPS=ON \
	-DBUILD_LTO=OFF \
	-DSKIP_GIT=ON \
	-DGIT_TAG=$(shell echo $(LIBRETRO_MGBA_VERSION) | cut -c1-7) \
	-DGIT_COMMIT=$(LIBRETRO_MGBA_VERSION) \
	-DGIT_COMMIT_SHORT=$(shell echo $(LIBRETRO_MGBA_VERSION) | cut -c1-7) \
	-DCMAKE_C_FLAGS="$(TARGET_CFLAGS) $(X7_LIBRETRO_CC_FLAGS)"

define LIBRETRO_MGBA_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(LIBRETRO_MGBA_BUILDDIR)/mgba_libretro.so,mgba)
endef

$(eval $(cmake-package))
