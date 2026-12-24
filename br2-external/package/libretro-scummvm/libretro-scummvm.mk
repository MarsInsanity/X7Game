################################################################################
#
# libretro-scummvm
#
################################################################################

LIBRETRO_SCUMMVM_VERSION = 9ca99835452ed8a1c2ef22d6e30a4795e5417877
LIBRETRO_SCUMMVM_SITE = $(call github,libretro,scummvm,$(LIBRETRO_SCUMMVM_VERSION))
LIBRETRO_SCUMMVM_LICENSE = GPL-3.0-or-later, BSD-3-Clause, LGPL-2.1-or-later, MIT (some parts), \
	libpng, IJG and libjpeg-turbo, GPL-2.0-or-later (libfaad, libmad, libmpeg2), \
	BSD-3-Clause (Tremor), LGPL-2.1 (FluidLite)
# the libraries that are compiled in from libretro-deps (below)
LIBRETRO_SCUMMVM_LICENSE_FILES = COPYING LICENSES/COPYING.BSD LICENSES/COPYING.LGPL LICENSES/COPYING.MIT \
	$(addprefix backends/platform/libretro/deps/libretro-deps/, \
		libpng/LICENSE libjpeg/LICENSE.md libfaad/COPYING libmad/COPYING \
		libmpeg2/COPYING tremor/COPYING fluidlite/LICENSE)

# The libretro makefile clones these two while make reads its makefile
# (dependencies.mk, scripts/configure_submodules.sh). Buildroot downloads the
# pinned commits itself and the patch keeps the folders it unpacks them to.
LIBRETRO_SCUMMVM_DEPS_VERSION = e639e0c26fdbbacd7a9ab70a831c4def406a4e3e
LIBRETRO_SCUMMVM_COMMON_VERSION = 879c8d507b0b52e77e27d759239c2b5df1e26dfd
LIBRETRO_SCUMMVM_EXTRA_DOWNLOADS = \
	$(call github,libretro,libretro-deps,$(LIBRETRO_SCUMMVM_DEPS_VERSION))/libretro-deps-$(LIBRETRO_SCUMMVM_DEPS_VERSION).tar.gz \
	$(call github,libretro,libretro-common,$(LIBRETRO_SCUMMVM_COMMON_VERSION))/libretro-common-$(LIBRETRO_SCUMMVM_COMMON_VERSION).tar.gz

define LIBRETRO_SCUMMVM_DEPS_EXTRACT
	mkdir -p $(@D)/backends/platform/libretro/deps
	$(call suitable-extractor,libretro-deps-$(LIBRETRO_SCUMMVM_DEPS_VERSION).tar.gz) \
		$(LIBRETRO_SCUMMVM_DL_DIR)/libretro-deps-$(LIBRETRO_SCUMMVM_DEPS_VERSION).tar.gz | \
		$(TAR) -C $(@D)/backends/platform/libretro/deps $(TAR_OPTIONS) -
	$(call suitable-extractor,libretro-common-$(LIBRETRO_SCUMMVM_COMMON_VERSION).tar.gz) \
		$(LIBRETRO_SCUMMVM_DL_DIR)/libretro-common-$(LIBRETRO_SCUMMVM_COMMON_VERSION).tar.gz | \
		$(TAR) -C $(@D)/backends/platform/libretro/deps $(TAR_OPTIONS) -
	mv $(@D)/backends/platform/libretro/deps/libretro-deps-$(LIBRETRO_SCUMMVM_DEPS_VERSION) \
		$(@D)/backends/platform/libretro/deps/libretro-deps
	mv $(@D)/backends/platform/libretro/deps/libretro-common-$(LIBRETRO_SCUMMVM_COMMON_VERSION) \
		$(@D)/backends/platform/libretro/deps/libretro-common
endef
LIBRETRO_SCUMMVM_POST_EXTRACT_HOOKS += LIBRETRO_SCUMMVM_DEPS_EXTRACT

# platform=gcw0 is upstream's MIPS handheld target: it turns off MT-32,
# libco and imgui and uses the bundled Tremor decoder, all for this kind of
# machine. Its CC/CXX/AR/RANLIB/LD point at /opt/gcw0; the ones on the make
# command line win, LD and RANLIB are given again here. ScummVM's makefile
# wants AR with its flags in it ("ar cru"), where X7_LIBRETRO_MAKE gives the
# plain ar.
# LITE=1: the classic 2D adventure engines in lite_engines.list, not the
# whole set (patch 0002 adds adl for the Hi-Res Adventures).
# USE_HIGHRES=1: gcw0 has a 320x240 screen and turns it off, which
# also drops agos2, groovie, sword1, sword2, touche and sci32 from the LITE
# list; this console has a 640x480 screen.
# FORCE_OPENGLNONE=1/HAVE_OPENGLES2=0: software drawing only.
# GIT_TAG: git would report the X7 Game checkout around the build folder.
LIBRETRO_SCUMMVM_MAKE_OPTS = \
	platform=gcw0 \
	LITE=1 \
	USE_HIGHRES=1 \
	HAVE_OPENGLES2=0 \
	FORCE_OPENGLNONE=1 \
	AR="$(TARGET_AR) cru" \
	LD="$(TARGET_CXX)" \
	RANLIB="$(TARGET_RANLIB)" \
	GIT_TAG='"$(shell echo $(LIBRETRO_SCUMMVM_VERSION) | cut -c1-7)"'

define LIBRETRO_SCUMMVM_BUILD_CMDS
	$(call X7_LIBRETRO_MAKE,$(@D)/backends/platform/libretro,Makefile,$(LIBRETRO_SCUMMVM_MAKE_OPTS))
endef

# The data files the LITE engines need, the default GUI theme and its icons
# and translations, and the virtual keyboard pack (Select opens it; the
# console has no keyboard). The core looks in the frontend system folder
# (/share/bios/scummvm) first and then in /usr/share/scummvm (patch 0004).
define LIBRETRO_SCUMMVM_INSTALL_TARGET_CMDS
	$(call X7_LIBRETRO_INSTALL,$(@D)/backends/platform/libretro/scummvm_libretro.so,scummvm)
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/share/scummvm/theme $(TARGET_DIR)/usr/share/scummvm/extra
	$(INSTALL) -m 0644 \
		$(@D)/gui/themes/scummremastered.zip \
		$(@D)/gui/themes/gui-icons.dat \
		$(@D)/gui/themes/translations.dat \
		$(TARGET_DIR)/usr/share/scummvm/theme/
	$(INSTALL) -m 0644 \
		$(@D)/dists/engine-data/drascula.dat \
		$(@D)/dists/engine-data/encoding.dat \
		$(@D)/dists/engine-data/kyra.dat \
		$(@D)/dists/engine-data/lure.dat \
		$(@D)/dists/engine-data/mort.dat \
		$(@D)/dists/engine-data/queen.tbl \
		$(@D)/dists/engine-data/sky.cpt \
		$(@D)/dists/engine-data/teenagent.dat \
		$(@D)/dists/pred.dic \
		$(@D)/backends/vkeybd/packs/vkeybd_default.zip \
		$(TARGET_DIR)/usr/share/scummvm/extra/
endef

$(eval $(generic-package))
