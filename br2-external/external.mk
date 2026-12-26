################################################################################
#
# Helpers for the libretro core packages (package/libretro-*)
#
# Cores are built with their own libretro makefile, platform=unix, and the
# Buildroot cross toolchain. CFLAGS are NOT overridden on the make command
# line (that would wipe the core makefile's own -D/-I flags): the toolchain
# already defaults to MIPS32r2 / hard-float FPXX; the extra flags go into CC
# and CXX instead.
#
#   define LIBRETRO_FOO_BUILD_CMDS
#   	$(call X7_LIBRETRO_MAKE,$(@D),Makefile.libretro,ARCH=mips SOME_OPT=1)
#   endef
#   define LIBRETRO_FOO_INSTALL_TARGET_CMDS
#   	$(call X7_LIBRETRO_INSTALL,$(@D)/foo_libretro.so,foo)
#   endef
#
################################################################################

# GCC 14 turned several old-C warnings into errors that older cores trip on
X7_LIBRETRO_CC_FLAGS = -mtune=74kf2_1 -fcommon \
	-Wno-error=implicit-function-declaration -Wno-error=incompatible-pointer-types \
	-Wno-error=int-conversion -Wno-error=implicit-int -Wno-error=return-mismatch
X7_LIBRETRO_CXX_FLAGS = -mtune=74kf2_1

# $(1) = directory to run make in, $(2) = makefile, $(3) = extra make arguments
X7_LIBRETRO_MAKE = $(TARGET_MAKE_ENV) $(MAKE) -C $(1) -f $(2) platform=unix \
	CC="$(TARGET_CC) $(X7_LIBRETRO_CC_FLAGS)" \
	CXX="$(TARGET_CXX) $(X7_LIBRETRO_CXX_FLAGS)" \
	AR="$(TARGET_AR)" STRIP="$(TARGET_STRIP)" $(3)

# $(1) = the built core, $(2) = its name: installed as
# /usr/lib/libretro/$(2)_libretro.so (what the launcher passes to RetroArch)
X7_LIBRETRO_INSTALL = $(INSTALL) -D -m 0755 $(1) $(TARGET_DIR)/usr/lib/libretro/$(2)_libretro.so

################################################################################
#
# The programs of the console's start: BusyBox (init and the scripts' shell),
# x7-early (x7-hwmon, x7-padd, x7-datapart) and the frontend
#
# From the kernel to the menu the console mostly reads these three from the
# card, and starts BusyBox a few dozen times. So they are
#   - static and for a fixed address: nothing to load beside them, no symbols
#     to look up, no pages to patch (the frontend alone had 28,000 places).
#     The price: they are not at a random address each time, as the system's
#     other programs are.
#   - in the order the start uses them: board/r36sx/start-order/*.order names
#     the functions and the data it touches before the menu's first picture,
#     and the linker puts those first, side by side. squashfs unpacks 128 KB
#     at a time, and spread over the file they were in nearly every block.
#     A name the program no longer has is ignored: a list that is out of date
#     costs speed, nothing else. tools/start-order/README.md: how they are made.
# --wrap: the C run-time's start would read the whole table of stack frames in
# every program, for C++ exceptions, which none of them has.
#
################################################################################
X7_START_CFLAGS = -fno-pie -mno-shared -mplt -ffunction-sections -fdata-sections \
	-Wa,-mno-pdr
# $(1) = the name of the list. With X7_START_MAPS=DIR on make's command line
# the programs are built without the lists, and their link maps go to DIR: the
# first step to new lists.
X7_START_ORDER = -Wl,--wrap=__register_frame_info -Wl,--wrap=__deregister_frame_info \
	-Wl,$(if $(X7_START_MAPS),-Map=$(X7_START_MAPS)/$(1).map,--section-ordering-file=$(BR2_EXTERNAL_X7GAME_PATH)/board/r36sx/start-order/$(1).order)
X7_START_LDFLAGS = -static -Wl,--gc-sections $(call X7_START_ORDER,$(1))

# BusyBox is Buildroot's package: CONFIG_STATIC is in busybox.fragment, and its
# own makefile splits the sections and drops the unused ones
BUSYBOX_CFLAGS += $(X7_START_CFLAGS)
BUSYBOX_LDFLAGS += $(call X7_START_ORDER,busybox)

include $(sort $(wildcard $(BR2_EXTERNAL_X7GAME_PATH)/package/*/*.mk))
