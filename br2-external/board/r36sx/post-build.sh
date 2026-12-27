#!/bin/sh
# Buildroot post-build: $1 = the target directory.
set -e
TARGET=$1

mkdir -p "$TARGET/boot" "$TARGET/root" "$TARGET/share" "$TARGET/usr/share/x7game"
# the legacy uImage magic, for x7-update (plain or V2.7-wrapped boot files)
printf '\047\005\031\126' > "$TARGET/usr/share/x7game/uimage-magic"
chmod 0755 "$TARGET"/etc/init.d/S*x7* "$TARGET"/etc/init.d/rcS \
	"$TARGET"/etc/init.d/rcL "$TARGET"/etc/init.d/rcK "$TARGET"/usr/bin/x7-* \
	"$TARGET/usr/sbin/x7-usb-gadget" "$TARGET/usr/sbin/x7-report" "$TARGET/usr/sbin/x7-update" "$TARGET/usr/sbin/x7-datarepair" \
	"$TARGET/usr/sbin/x7-bugreport" \
	"$TARGET/usr/libexec/x7-launch-userapp.sh" \
	"$TARGET/usr/libexec/x7-launch-port.sh" \
	"$TARGET/usr/libexec/x7-launch-retroarch.sh" \
	"$TARGET/usr/libexec/x7-usb-shell" "$TARGET/usr/libexec/x7-devopts" \
	"$TARGET/usr/libexec/x7-say" "$TARGET/usr/libexec/x7-clock" \
	"$TARGET/usr/libexec/x7-battery" "$TARGET/usr/libexec/x7-padd-log" \
	"$TARGET/usr/libexec/x7-fe-start" "$TARGET/usr/libexec/x7-after" \
	"$TARGET/usr/libexec/x7-keyscrub" \
	"$TARGET/usr/libexec/x7-childmode" "$TARGET/usr/libexec/x7-apppid.sh" \
	"$TARGET/usr/libexec/x7-uptime.sh"

# Start scripts with nothing to do: there is no /etc/sysctl.conf or
# /etc/sysctl.d (S02sysctl would still run find, xargs and logger at every
# boot), and the kernel has no module support (S11modules). The sysctl
# applet stays for the USB shell. Bring S02sysctl back if a sysctl file is
# ever added.
rm -f "$TARGET/etc/init.d/S02sysctl" "$TARGET/etc/init.d/S11modules"

# With BR2_PACKAGE_X7_REMOTE=n the daemon is not in the image: leave no
# respawn line for it, or init loops restarting a binary that is not there
# (a wrapper that exits at once would loop just the same).
if ! test -e "$TARGET/usr/sbin/x7-remoted"; then
	sed -i '/x7-remoted/d' "$TARGET/etc/inittab"
fi

# Audio files nothing uses: the speaker-test voice samples and data
# (x7-soundtest only plays sine tones) and alsa-lib's shared-memory sound
# server. alsa.conf, cards/ and pcm/ in /usr/share/alsa must stay.
rm -rf "$TARGET/usr/share/sounds/alsa" "$TARGET/usr/share/alsa/speaker-test"
rm -f "$TARGET/usr/bin/aserver"

# exfatprogs: only mkfs.exfat (S05x7data) and fsck.exfat (x7-datarepair) are
# used; the other tools are for PCs and the shell.
rm -f "$TARGET"/usr/sbin/tune.exfat "$TARGET"/usr/sbin/exfatlabel \
	"$TARGET"/usr/sbin/dump.exfat "$TARGET"/usr/sbin/exfat2img

# Every dynamically linked executable that needs glibc must export
# _IO_stdin_used. glibc switches the process's std streams on that symbol:
# without it, a binary linked with a version script that makes every symbol
# local (RetroArch's x7-noexport.map, { local: *; }) silently gets the old
# GLIBC_2.0 libio ABI, and the first fwrite to stdout (the in-game menu's
# SAVE/LOAD_STATE_SLOT reply) segfaults in _IO_file_xsputn@GLIBC_2.0.
#
# A static executable has no dynamic symbols and no NEEDED libraries, and a
# dynamic one that does not link libc.so.6 does not use glibc's stdio: both
# are skipped by those rules. Every other one must carry the symbol.
READELF=
if [ -n "${TARGET_CROSS:-}" ]; then
	READELF="${TARGET_CROSS}readelf"
elif [ -n "${HOST_DIR:-}" ]; then
	for tool in "$HOST_DIR"/bin/*-readelf; do
		if [ -x "$tool" ]; then
			READELF=$tool
			break
		fi
	done
fi
if [ -z "$READELF" ]; then
	READELF=$(command -v readelf 2>/dev/null || true)
fi
if [ -z "$READELF" ] || ! "$READELF" --version >/dev/null 2>&1; then
	echo "post-build: no usable readelf (tried \$TARGET_CROSS, \$HOST_DIR/bin, \$PATH)" >&2
	echo "post-build: cannot check _IO_stdin_used in the target executables" >&2
	exit 1
fi

elf_list=$(mktemp)
for d in /usr/bin /usr/sbin /usr/libexec /bin /sbin; do
	[ -d "$TARGET$d" ] || continue
	find "$TARGET$d" -type f -perm -u+x >> "$elf_list"
done
checked_retroarch=0
while IFS= read -r f; do
	# a script is executable too, and links no glibc
	if ! magic=$(od -An -tx1 -N4 "$f" 2>/dev/null); then
		echo "post-build: could not read \"${f#$TARGET}\"" >&2
		rm -f "$elf_list"
		exit 1
	fi
	[ "$(printf '%s' "$magic" | tr -d ' \n')" = 7f454c46 ] || continue
	if ! dynamic=$("$READELF" -d "$f" 2>/dev/null); then
		echo "post-build: readelf -d failed on \"${f#$TARGET}\"" >&2
		rm -f "$elf_list"
		exit 1
	fi
	# not linked against glibc: no libio ABI to choose
	case $dynamic in
	*libc.so.6*) ;;
	*) continue ;;
	esac
	if [ "$f" = "$TARGET/usr/bin/retroarch" ]; then
		checked_retroarch=1
	fi
	if ! syms=$("$READELF" --dyn-syms -W "$f" 2>/dev/null); then
		echo "post-build: readelf --dyn-syms failed on \"${f#$TARGET}\"" >&2
		rm -f "$elf_list"
		exit 1
	fi
	# a defined export; a version suffix (e.g. @@VER) is allowed, "$8"
	# alone would miss readelf's extra MIPS columns
	if ! printf '%s\n' "$syms" | awk '
		{
			if ($0 ~ / UND /)
				next
			for (i = 1; i <= NF; i++)
			{
				n = $i
				sub(/@.*/, "", n)
				if (n == "_IO_stdin_used")
				{
					found = 1
					exit
				}
			}
		}
		END { exit !found }'
	then
		echo "post-build: \"${f#$TARGET}\" needs glibc but does not export _IO_stdin_used" >&2
		echo "post-build: its stdio is the old GLIBC_2.0 ABI and crashes on the first write" >&2
		rm -f "$elf_list"
		exit 1
	fi
done < "$elf_list"
rm -f "$elf_list"
if [ "$checked_retroarch" != 1 ]; then
	echo "post-build: /usr/bin/retroarch was not checked for _IO_stdin_used" >&2
	echo "post-build: it is missing, or not a dynamic glibc executable" >&2
	exit 1
fi

# RetroArch puts a game's saves into a folder with the core's own name for
# itself: under another name an updated core would not find those people have.
# tests/seconds/folders.txt has the names; each must be in its core.
folders=$(dirname "$0")/../../../tests/seconds/folders.txt
for f in "$TARGET"/usr/lib/libretro/*_libretro.so; do
	[ -e "$f" ] || continue
	core=${f##*/}
	name=$(sed -n "s/^${core%_libretro.so}	//p" "$folders")
	# (to its end: "Snes9x 2005" is in "Snes9x 2005 Plus", too)
	if [ -z "$name" ] ||
	   ! tr '\000' '\n' < "$f" | LC_ALL=C grep -aq -- "$name\$"; then
		echo "post-build: $core does not have the name of its save folder (\"$name\", $folders)" >&2
		exit 1
	fi
done

cat > "$TARGET/etc/x7game-release" <<EOF
X7_VERSION=${X7_VERSION:-dev}
X7_BOARD=r36sx
X7_COMMIT=${X7_COMMIT:-unknown}
BUILDROOT=${BR2_VERSION:-unknown}
EOF
