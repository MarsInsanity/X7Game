#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# build-folder.sh <work dir> - scripts/build.sh and an OUTPUT_DIR used before.
#
# Buildroot does no step again whose stamp is there, so a package copied from
# this repository (SITE_METHOD = local) would stay as it was first built.
# build.sh runs here as it is, from a copy of the tree, with a stand-in for
# Buildroot: it reads the real .mk files and defconfig, copies and "builds"
# the packages with stamps, and notes every call. What is local is asked of
# make, which reads the .mk files its own way: build.sh's list must be the same.
set -u
REPO=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
W=${1:?work dir}
BUILD_SH=${BUILD_SH:-$REPO/scripts/build.sh}
rm -rf "$W"
mkdir -p "$W/tree/scripts" "$W/tree/br2-external" "$W/br"
T=$W/tree O=$W/out DEF=$W/tree/br2-external/configs/x7game_r36sx_defconfig
fail=0

ck() {	# ck <what> <got> <wanted>
	if [ "$2" = "$3" ]; then
		echo "ok: $1"
	else
		printf 'FAIL: %s\n  got:    %s\n  wanted: %s\n' "$1" "$2" "$3"
		fail=1
	fi
}

cp "$BUILD_SH" "$T/scripts/build.sh"
cp -r "$REPO/br2-external/external.mk" "$REPO/br2-external/configs" \
	"$REPO/br2-external/package" "$T/br2-external/"
printf '#!/bin/sh\n' > "$T/scripts/check-kernel-config.sh"
chmod +x "$T/scripts/check-kernel-config.sh"

# --- the stand-in: Buildroot's own Makefile (the defconfig) ...
cat > "$W/br/Makefile" <<'EOF'
export BR2_VERSION := stand-in
x7game_r36sx_defconfig:
	@mkdir -p $(O)/build $(O)/images $(O)/target
	@echo $@ >> $(O)/calls
	@grep BR2_ $(BR2_EXTERNAL)/configs/$@ > $(O)/.config
	@echo 'BR2_EXTERNAL_X7GAME_PATH = $(BR2_EXTERNAL)' > $(O)/Makefile
	@cat $(CURDIR)/out.mk >> $(O)/Makefile
EOF
# ... and the output folder's (the packages, each with its stamps)
cat > "$W/br/out.mk" <<'EOF'
all:
include .config
pkgname = $(lastword $(subst /, ,$(dir $(lastword $(MAKEFILE_LIST)))))
UPPERCASE = $(shell echo '$(1)' | tr 'a-z-' 'A-Z_')
define inner
NAME_$(1) := $(2)
DIR_$(1) = build/$(1)-$$($(2)_VERSION)
ifeq ($$(BR2_PACKAGE_$(2)),y)
ENABLED += $(1)
LOCAL += $$(if $$(filter local,$$($(2)_SITE_METHOD)),$(1))
$$(DIR_$(1))/.stamp_rsynced:
	@mkdir -p $$(@D)
	@$$(if $$(filter local,$$($(2)_SITE_METHOD)),cp -au $$($(2)_SITE)/. $$(@D))
	@touch $$@
$$(DIR_$(1))/.stamp_installed: | $$(DIR_$(1))/.stamp_rsynced
	@echo $(1) >> built
	@if [ -e $$(@D)/x7-mark ]; then cp $$(@D)/x7-mark target/$(1); fi
	@touch $$@
all: $$(DIR_$(1))/.stamp_installed
endif
$(1)-dirclean:
	rm -Rf $$(DIR_$(1))
endef
generic-package = $(call inner,$(pkgname),$(call UPPERCASE,$(pkgname)))
cmake-package = $(generic-package)
include $(BR2_EXTERNAL_X7GAME_PATH)/external.mk
ifeq ($(filter show-%,$(MAKECMDGOALS)),)
$(shell echo '$(or $(MAKECMDGOALS),all)' >> calls)
endif
all:
	@touch images/x7game-test.img
linux-configure:
show-local:
	@echo $(sort $(LOCAL))
show-dependents:
	@echo $(foreach p,$(ENABLED),$(foreach d,$(filter $(LOCAL),$($(NAME_$(p))_DEPENDENCIES)),$(p):$(d)))
EOF

build() {	# one run; its calls in $W/calls, the packages it built in $W/built
	rm -f "$O/calls" "$O/built"
	env -u X7_VERSION -u X7_COMMIT -u X7_V27_KEY -u JOBS \
		BR_DIR="$W/br" BR_VERSION=stand-in \
		bash "$T/scripts/build.sh" "$O" > "$W/log" 2>&1 ||
		{ echo "FAIL: build.sh:"; tail -n 20 "$W/log"; exit 1; }
	cp "$O/calls" "$W/calls"
	sort "$O/built" 2>/dev/null | paste -sd' ' > "$W/built"
}
ask() { make -s -C "$O" "show-$1"; }
mark() {	# the sources of every local package change (and are not newer)
	local f
	for f in "$T"/br2-external/package/x7-*/src; do
		echo "$1" > "$f/x7-mark"
		touch -d '2020-01-01' "$f/x7-mark"
	done
}
shipped() {	# which mark each local package has in the image
	local p
	for p in $(ask local); do printf '%s=%s ' "$p" "$(cat "$O/target/$p")"; done
}
all_with() { local p; for p in $(ask local); do printf '%s=%s ' "$p" "$1"; done; }
cleaned() { grep -- -dirclean "$W/calls" | tr ' ' '\n' | sed 's/-dirclean$//' | sort | paste -sd' '; }

mark first
build
ck "a new folder: the calls it always made" "$(paste -sd, "$W/calls")" \
	"x7game_r36sx_defconfig,linux-configure,all"
ck "every package was built" "$(wc -w < "$W/built")" \
	"$(grep -lxF -f <(sed -n 's/^\(BR2_PACKAGE_.*\)=y$/config \1/p' "$DEF") \
		"$T"/br2-external/package/*/Config.in | wc -l)"
local_pkgs=$(ask local)
[ "$(wc -w <<< "$local_pkgs")" -ge 6 ] ||
	{ echo "FAIL: only these are local: $local_pkgs"; fail=1; }

mark second
build
ck "a folder used before: cleaned, all that make calls local" "$(cleaned)" "$local_pkgs"
ck "... and only those were built again" "$(cat "$W/built")" "$local_pkgs"
ck "... and the image has their new sources" "$(shipped)" "$(all_with second)"
ck "nothing depends on them (it would be built with old files)" "$(ask dependents)" ""

# a package nobody told build.sh about, and one that is turned off
N=$T/br2-external/package/x7-newcomer
mkdir -p "$N/src"
cat > "$N/x7-newcomer.mk" <<'EOF'
X7_NEWCOMER_VERSION = 2
X7_NEWCOMER_SITE = $(BR2_EXTERNAL_X7GAME_PATH)/package/x7-newcomer/src
X7_NEWCOMER_SITE_METHOD	:=	local
$(eval $(generic-package))
EOF
sed -i '/^BR2_PACKAGE_X7_REMOTE=y$/d' "$DEF"
echo 'BR2_PACKAGE_X7_NEWCOMER=y' >> "$DEF"
mark third
build
ck "a new package has no folder to clean, a disabled one is left alone" "$(cleaned)" \
	"$(tr ' ' '\n' <<< "$local_pkgs" | grep -vx x7-remote | paste -sd' ')"
mark fourth
build
ck "the next time the new one is cleaned too" "$(cleaned)" "$(ask local)"
ck "... and shipped with its new sources" "$(cat "$O/target/x7-newcomer")" fourth
exit $fail
