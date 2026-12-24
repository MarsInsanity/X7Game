################################################################################
#
# libretro-vice-xvic
#
################################################################################

LIBRETRO_VICE_XVIC_VERSION = cd72607de795d70fee50b77b8ada053c7847ef55
LIBRETRO_VICE_XVIC_SITE = $(call github,libretro,vice-libretro,$(LIBRETRO_VICE_XVIC_VERSION))
LIBRETRO_VICE_XVIC_LICENSE = GPL-2.0-or-later
LIBRETRO_VICE_XVIC_LICENSE_FILES = COPYING

# libretro-core.c is CRLF in the repository while the patches are LF:
# strip the CRs before the patches are applied.
define LIBRETRO_VICE_XVIC_LF
	$(SED) 's/\r$$//' $(@D)/libretro/libretro-core.c
endef
LIBRETRO_VICE_XVIC_PRE_PATCH_HOOKS += LIBRETRO_VICE_XVIC_LF

# C and C++ (ReSID is C++). EMUTYPE picks the machine; the makefile's
# platform=unix rules build vice_xvic_libretro.so. GIT_VERSION: git would
# report the X7 Game checkout around output/.
LIBRETRO_VICE_XVIC_MAKE_OPTS = \
	EMUTYPE=xvic \
	GIT_VERSION='" $(shell echo $(LIBRETRO_VICE_XVIC_VERSION) | cut -c1-7)"'

define LIBRETRO_VICE_XVIC_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile,$(LIBRETRO_VICE_XVIC_MAKE_OPTS))
endef

define LIBRETRO_VICE_XVIC_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/vice_xvic_libretro.so,vice_xvic)
endef

$(eval $(generic-package))
