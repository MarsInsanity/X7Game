################################################################################
#
# libretro-fbalpha2012-cps3
#
################################################################################

LIBRETRO_FBALPHA2012_CPS3_VERSION = 57f8015c2e0cdebcf42d3add2c314bb7448f9421
LIBRETRO_FBALPHA2012_CPS3_SITE = $(call github,libretro,fbalpha2012_cps3,$(LIBRETRO_FBALPHA2012_CPS3_VERSION))
LIBRETRO_FBALPHA2012_CPS3_LICENSE = FB Alpha non-commercial, MAME non-commercial, Zlib (zlib, minizip)
LIBRETRO_FBALPHA2012_CPS3_LICENSE_FILES = svn-current/trunk/src/license.txt

# The flags are those of the CPS-1 and CPS-2 cores, see
# libretro-fbalpha2012-cps2.mk. GIT_VERSION: git would report the X7 Game
# checkout around output/.
LIBRETRO_FBALPHA2012_CPS3_MAKE_OPTS = \
	CC="$(TARGET_CC) $(X7_LIBRETRO_CC_FLAGS) -fsigned-char -fno-strict-aliasing" \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS) -fsigned-char -fno-strict-aliasing -Wno-narrowing" \
	GIT_VERSION=" $(shell echo $(LIBRETRO_FBALPHA2012_CPS3_VERSION) | cut -c1-7)"

define LIBRETRO_FBALPHA2012_CPS3_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/svn-current/trunk,makefile.libretro,$(LIBRETRO_FBALPHA2012_CPS3_MAKE_OPTS))
endef

define LIBRETRO_FBALPHA2012_CPS3_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/svn-current/trunk/fbalpha2012_cps3_libretro.so,fbalpha2012_cps3)
endef

$(eval $(generic-package))
