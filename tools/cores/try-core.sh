#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# try-core.sh - build a libretro core's package the way the image does, and
# run the core on this PC (qemu-mipsel, no console needed).
#
#   try-core.sh build <package>...    e.g. libretro-quicknes: downloaded,
#                                     patched, built and installed by the real
#                                     Buildroot with X7 Game's compiler
#   try-core.sh run <core> [coretest options] <game>
#                                     e.g. quicknes -n 600 game.nes
#                                     (coretest.c says what the options are);
#                                     a .zip is handed over as RetroArch does it
#   try-core.sh check <core> [coretest options] <game>
#                                     run, and the save state checks: replay
#                                     in one run, and saved in one run and
#                                     loaded in a fresh one, as Resume does.
#                                     Exit 0: both work, or the core says it
#                                     has no save states
#   try-core.sh missing <core>        the libraries it needs that the image
#                                     has not
#
# A failed build ends with the last lines of its log; the whole log is
# $X7_CORES/log/<package>.log.
#
# Environment:
#   X7_TOOLCHAIN  the host folder of a finished X7 Game build (its compiler is
#                 used as it is; nothing in there is changed)
#   X7_BR         the Buildroot source that build was made with
#   X7_CORES      where downloads, builds and logs go (default ~/x7cores). Each
#                 checkout of X7 Game has its own build folder in it, by its
#                 folder's name; a second checkout of that name needs its own
#                 X7_CORES.
#   X7_LOCK       a lock file: builds wait for it (flock), so that heavy jobs
#                 of several checkouts run one after the other
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
EXT=$ROOT/br2-external
CORES=${X7_CORES:-$HOME/x7cores}
OUT=$CORES/out-$(basename "$ROOT")
TOOLCHAIN=${X7_TOOLCHAIN:-}
BR=${X7_BR:-}
DL=$CORES/dl

die() { echo "try-core: $*" >&2; exit 1; }

# Buildroot refuses a PATH with spaces (WSL adds the Windows one)
clean() {
	env -i HOME="$HOME" USER="${USER:-x7}" TERM="${TERM:-dumb}" LANG=C.UTF-8 \
		PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin "$@"
}

need_env() {
	[ -x "$TOOLCHAIN/bin/mipsel-linux-gcc" ] ||
		die "X7_TOOLCHAIN: no bin/mipsel-linux-gcc in '$TOOLCHAIN'"
	[ -f "$BR/Makefile" ] || die "X7_BR: no Buildroot in '$BR'"
}

# The build folder: X7 Game's CPU settings with the finished compiler, and
# every libretro package there is. Made again when a package was added.
configure() {
	local cfg=$OUT/try-core.defconfig f
	need_env
	mkdir -p "$OUT" "$DL" "$CORES/log"
	[ -f "$OUT/checkout" ] || echo "$ROOT" > "$OUT/checkout"
	[ "$(cat "$OUT/checkout")" = "$ROOT" ] ||
		die "$OUT is the build folder of $(cat "$OUT/checkout"): set X7_CORES to another folder"
	{
		# the CPU, as in the image's defconfig
		grep -E '^(BR2_mipsel|BR2_mips_32r2|BR2_MIPS_FP32_MODE_XX|BR2_TARGET_OPTIMIZATION|BR2_OPTIMIZE_2)=|^# BR2_MIPS_SOFT_FLOAT' \
			"$EXT/configs/x7game_r36sx_defconfig"
		cat <<-EOF
		BR2_TOOLCHAIN_EXTERNAL=y
		BR2_TOOLCHAIN_EXTERNAL_CUSTOM=y
		BR2_TOOLCHAIN_EXTERNAL_PREINSTALLED=y
		BR2_TOOLCHAIN_EXTERNAL_PATH="$TOOLCHAIN"
		BR2_TOOLCHAIN_EXTERNAL_CUSTOM_PREFIX="mipsel-linux"
		BR2_TOOLCHAIN_EXTERNAL_GCC_14=y
		BR2_TOOLCHAIN_EXTERNAL_HEADERS_6_19=y
		BR2_TOOLCHAIN_EXTERNAL_CUSTOM_GLIBC=y
		BR2_TOOLCHAIN_EXTERNAL_CXX=y
		# BR2_TOOLCHAIN_EXTERNAL_INET_RPC is not set
		BR2_DL_DIR="$DL"
		BR2_PACKAGE_RETROARCH=y
		EOF
		grep -hoE '^config BR2_PACKAGE_LIBRETRO_[A-Z0-9_]+' \
			"$EXT"/package/libretro-*/Config.in | sed 's/^config //; s/$/=y/' | sort
	} > "$cfg.new"
	if ! cmp -s "$cfg.new" "$cfg" || [ ! -f "$OUT/.config" ]; then
		mv "$cfg.new" "$cfg"
		clean make -s -C "$BR" O="$OUT" BR2_EXTERNAL="$EXT" \
			BR2_DEFCONFIG="$cfg" defconfig > "$CORES/log/configure.log" 2>&1 ||
			{ tail -n 20 "$CORES/log/configure.log" >&2; die "configure failed"; }
		# a line that did not survive is a package that is not in
		# libretro-cores.in, or one with a dependency that is off
		while IFS= read -r f; do
			case $f in
			BR2_*) grep -qxF "$f" "$OUT/.config" || echo "try-core: not in the configuration: $f" >&2 ;;
			esac
		done < "$cfg"
	else
		rm -f "$cfg.new"
	fi
}

locked() {
	if [ -n "${X7_LOCK:-}" ]; then flock -o "$X7_LOCK" "$@"; else "$@"; fi
}

build_one() {
	local pkg=$1 log=$CORES/log/$1.log t0
	t0=$(date +%s)
	if locked env -i HOME="$HOME" USER="${USER:-x7}" TERM=dumb LANG=C.UTF-8 \
		PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
		bash -c "make -C '$OUT' $pkg-dirclean && make -C '$OUT' $pkg" > "$log" 2>&1; then
		echo "built $pkg in $(($(date +%s) - t0)) s"
	else
		echo "BUILD FAILED: $pkg ($log)"
		grep -anE '(error|Error|undefined reference|No such file|cannot find)' "$log" | tail -n 12 | cut -c1-300
		tail -n 4 "$log" | cut -c1-300
		return 1
	fi
}

# coretest, built with the console's compiler
coretest() {
	local src=$ROOT/tools/cores/coretest.c inc
	inc=$(find "$OUT/build" -maxdepth 4 -path '*retroarch-*/libretro-common/include' 2>/dev/null | head -n 1)
	if [ -z "$inc" ]; then
		clean make -C "$OUT" retroarch-extract > "$CORES/log/retroarch-extract.log" 2>&1 ||
			die "no libretro.h: retroarch-extract failed ($CORES/log/retroarch-extract.log)"
		inc=$(find "$OUT/build" -maxdepth 4 -path '*retroarch-*/libretro-common/include' | head -n 1)
	fi
	if [ ! -x "$OUT/coretest" ] || [ "$src" -nt "$OUT/coretest" ]; then
		"$TOOLCHAIN/bin/mipsel-linux-gcc" -O2 -Wall -Wextra -I"$inc" "$src" \
			-o "$OUT/coretest.new" -ldl
		mv "$OUT/coretest.new" "$OUT/coretest"
	fi
}

so_of() {
	local so=$OUT/target/usr/lib/libretro/$1_libretro.so
	[ -f "$so" ] || die "no core $so: build its package first"
	echo "$so"
}

# A zipped game as RetroArch hands it over (content_file_get_path() and
# content_file_load() in its tasks/task_content.c): a core that keeps zips
# (block_extract) gets the archive's path, the others the first file, by name,
# of a type they read. A core that no zipped game starts in ends here: on the
# console it would end with an error too. Sets game; may add to opts.
unzipped() {	# <core> <archive> <empty folder>
	local line types path f
	line=$(qemu-mipsel-static -cpu 74Kf -L "$OUT/target" "$OUT/coretest" \
		-I "$(so_of "$1")" | grep '^core:') || die "$1 does not load"
	types=${line#*; files: }; types=${types%%;*}
	path=${line#*; needs the path: }; path=${path%%;*}
	game=$2
	if [ "${line##*zip kept: }" = 1 ]; then
		[ "$path" = 1 ] ||
			die "$1 keeps zips (block_extract) but wants the file's contents (no need_fullpath): RetroArch starts no zipped game in it"
		return 0
	fi
	f=$(unzip -Z1 "$2" | grep -iE "\.($types)\$" | LC_ALL=C sort -f | head -n 1) ||
		die "$2 holds none of: $types"
	unzip -qo "$2" -d "$3"
	game=$3/$f
	opts+=(-z "$2")
}

# <core> [options] <game>
run() {
	local so
	so=$(so_of "$1")
	shift
	# 74Kf: the console's CPU, so an instruction it does not have stops
	# the run here too
	timeout "${X7_TIMEOUT:-600}" qemu-mipsel-static -cpu 74Kf \
		-L "$OUT/target" "$OUT/coretest" "${opts[@]}" "$so" "$@"
}

# a run of check's core with more options: its lines about states, and whether
# it ran to its end. The whole output is in the log.
states() {	# <log> <options> -- <game>
	local log=$1 rc=0
	shift
	opts=("${base[@]}")
	while [ "$1" != -- ]; do opts+=("$1"); shift; done
	shift
	run "$core" "$@" > "$log" || rc=$?
	grep -aE '^(state|FAILED)' "$log" || true
	[ $rc = 0 ] || echo "THE RUN FAILED (exit $rc)"
	return $rc
}
picture() { sed -n 's/^state file: picture .*: //p' "$1"; }

case "${1:-}" in
build)
	shift
	[ $# -gt 0 ] || die "build <package>..."
	configure
	bad=0
	for p in "$@"; do build_one "$p" || bad=1; done
	exit $bad
	;;
run|check)
	what=$1
	core=${2:-}
	[ $# -ge 2 ] || die "$what <core> [coretest options] <game>"
	shift 2
	configure
	coretest
	# the options go before the core, the game after it
	opts=()
	while [ $# -gt 1 ]; do opts+=("$1"); shift; done
	st=$(mktemp -d "${TMPDIR:-/tmp}/try-core.XXXXXX")
	trap 'rm -rf "$st"' EXIT
	case ${1:-} in
	*.[zZ][iI][pP]) mkdir "$st/zip"; unzipped "$core" "$1" "$st/zip"; set -- "$game" ;;
	esac
	run "$core" "$@"
	[ "$what" = check ] || exit 0
	base=("${opts[@]}")
	at=${X7_STATE_AT:-300} bad=0
	[ "$at" -ge 20 ] || die "X7_STATE_AT: 20 or more"
	echo "== a state saved at frame $at and played on in the same run"
	states "$st/log" -n $((at + 70)) -t "$at" -- "$@" || bad=1
	if grep -qa '^state: size=0 ' "$st/log"; then exit $bad; fi
	grep -qa '^state: .* replay same$' "$st/log" || bad=1
	echo "== a state saved in one run, loaded in a fresh one"
	states "$st/log" -n $((at + 70)) -S "$at:$st/state" -- "$@" || bad=1
	if [ -s "$st/state" ]; then
		# the fresh run starts 20 frames before the state, so that it
		# gets the same buttons on the same frames after it
		states "$st/log2" -f $((at - 20)) -n $((at + 70)) \
			-L "$at:$st/state" -- "$@" || bad=1
		a=$(picture "$st/log") b=$(picture "$st/log2")
		if [ -n "$a" ] && [ "$a" = "$b" ]; then
			echo "the same picture"
		else
			echo "ANOTHER PICTURE than in the first run"
			bad=1
		fi
	else
		echo "NO STATE was written"
		bad=1
	fi
	exit $bad
	;;
missing)
	[ -n "${2:-}" ] || die "missing <core>"
	so=$(so_of "$2")
	"$TOOLCHAIN/bin/mipsel-linux-readelf" -d "$so" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' |
	while read -r l; do
		if [ -e "$OUT/target/lib/$l" ] || [ -e "$OUT/target/usr/lib/$l" ]; then
			echo "has     $l"
		else
			echo "MISSING $l"
		fi
	done
	"$TOOLCHAIN/bin/mipsel-linux-size" "$so"
	;;
*)
	sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'
	exit 2
	;;
esac
