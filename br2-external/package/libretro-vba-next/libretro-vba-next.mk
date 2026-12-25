################################################################################
#
# libretro-vba-next
#
################################################################################

LIBRETRO_VBA_NEXT_VERSION = 3368846492beb2632d8d6b013582abb3b720689e
LIBRETRO_VBA_NEXT_SITE = $(call github,libretro,vba-next,$(LIBRETRO_VBA_NEXT_VERSION))
LIBRETRO_VBA_NEXT_LICENSE = GPL-2.0
LIBRETRO_VBA_NEXT_LICENSE_FILES = LICENSE

# C and C++. USE_THREADED_RENDERER=0: the console has one CPU core, a drawing
# thread would only add work (and pulls rthreads in, breaking the link).
# GIT_VERSION: git would report the X7 Game checkout around output/.
LIBRETRO_VBA_NEXT_MAKE_OPTS = \
	USE_THREADED_RENDERER=0 \
	GIT_VERSION='" $(shell echo $(LIBRETRO_VBA_NEXT_VERSION) | cut -c1-7)"'

define LIBRETRO_VBA_NEXT_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,$(LIBRETRO_VBA_NEXT_MAKE_OPTS))
endef

define LIBRETRO_VBA_NEXT_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/vba_next_libretro.so,vba_next)
endef

$(eval $(generic-package))
