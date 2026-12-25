################################################################################
#
# libretro-fake08
#
################################################################################

LIBRETRO_FAKE08_VERSION = 814991a2571ad3970e386cef48f3b148aa1c27b9
# git, not the GitHub tarball: the build needs the libs/z8lua submodule
LIBRETRO_FAKE08_SITE = https://github.com/jtothebell/fake-08.git
LIBRETRO_FAKE08_SITE_METHOD = git
LIBRETRO_FAKE08_GIT_SUBMODULES = YES
LIBRETRO_FAKE08_LICENSE = MIT, WTFPL-2 (zepto8), Zlib (PicoLove), LodePNG custom, CC-BY-SA-3.0 (ovals)
LIBRETRO_FAKE08_LICENSE_FILES = LICENSE.MD

# C++17; the makefile compiles every source with CXX and appends -O2 (no
# -Ofast / -ffast-math), so the stock cross compiler flags are fine.
define LIBRETRO_FAKE08_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/platform/libretro,Makefile)
endef

define LIBRETRO_FAKE08_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/platform/libretro/fake08_libretro.so,fake08)
endef

$(eval $(generic-package))
