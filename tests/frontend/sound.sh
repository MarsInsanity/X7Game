#!/bin/bash
# sound - the UI sounds (sfx.c) and Settings > Sound (sndpage.c). The test
# build has no sound card: what it would have played goes to a WAV file per
# run (X7FE_SFX_OUT), read back by sound_check.py with the log lines.
#   - the mixer: every sound started is heard when it starts, at the UI
#     volume (its square), and nothing in between;
#   - the console's volume at 0 (x7-hwmon's state file): silence;
#   - the Sound page: the volume and a choice saved and previewed, Off;
#   - the cartridge's slide and click on the launch and the return;
#   - the R36S's punch (About);
#   - with main.c's, launch.c's and nav.c's lines (the G3 hook lines): the
#     buttons' sounds, the end-of-list bump, the charger, the card given
#     back before a game, and the in-game menu silent (the card the
#     game's). Without them those checks are skipped, said as such.
#   - a card that never has room, and one whose write never returns
#     (sfxtest): the write gives up, and the release stays bounded.
# Sourced by pages.sh after the other scenarios, or run alone (it then
# builds and makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	SND_ALONE=1
fi
SNDNOW='2026-03-04 10:11:12'
SNDBASE=$FE/sndbase
SNDCFG=share/system/x7-settings.cfg
SNDSTATE=run/x7-display.state

snd_fresh() {
	rm -rf "$PGROOT" "$PGSHARE"
	cp -a "$SNDBASE" "$PGROOT"
	# the boot partition's settings file: Sound output is saved there,
	# around lines this build does not touch
	mkdir -p "$PGROOT/boot/x7game"
	printf '# X7 Game settings\nvolume_percent=25\n' \
		> "$PGROOT/boot/x7game/x7game.cfg"
	if [ "${PG_SEPARATE:-1}" = 1 ]; then
		mv "$PGROOT/share" "$PGSHARE" && ln -s "$PGSHARE" "$PGROOT/share"
	fi
	# x7-hwmon's state: the console's volume (60 % unless a run says)
	printf 'brightness=153\nvolume=%s\n' "${1:-60}" >"$PGROOT/$SNDSTATE"
}
snd_cfg() { printf '%s\n' "$@" >>"$PGROOT/$SNDCFG"; }
snd_run() {
	local tag=$1 toks=$2
	shift 2
	rm -f "$LOG/$tag.wav"
	run "$tag" "$PGROOT" "$toks" X7FE_NOW="$SNDNOW" \
	    X7FE_SFX_OUT="$LOG/$tag.wav" "$@"
}

[ -d "$SNDBASE" ] || { mktree "$SNDBASE"; chmod -R u+w "$SNDBASE"; }
# the hook lines are in: the key sounds, the charger, the releases
SND_HOOKS=0
grep -q 'sfx_key_begin' "$SRC/main.c" && grep -q 'sfx_release' "$SRC/launch.c" &&
	SND_HOOKS=1

echo "== SND: the UI sounds =="
# Settings: L1 (a tab), Down, Up, Up at the top (the end), A on Battery (it
# opens), B (back), R1 (a tab)
NAV='w300,L1,w700,D,w300,U,w300,U,w300,A,w700,B,w700,R1,w700,q'
snd_fresh 60
snd_run snd_nav "$NAV"
snd_fresh 0
snd_run snd_mute "$NAV"
# Settings > Sound (fourth in the list): the volume up a step (50 -> 60),
# Move's sound to Pad, then Dial from its list, then Off; a snapshot of
# each
SOUND='w300,L1,w700,D,D,D,D,A,w700'
snd_fresh 60
snd_run snd_page "$SOUND,sSND-page,R,w300,D,w200,D,w200,R,w300,sSND-pip,A,w700,sSND-radio,D,w100,A,w700,sSND-wood,R,w300,sSND-off,q"
cp "$PGROOT/$SNDCFG" "$LOG/snd_page.cfg"
# the same Pip at a UI volume of 25: the volume's square, (25/60)^2
snd_fresh 60
snd_cfg sfx_volume=25
snd_run snd_quiet "$SOUND,D,w200,D,w200,R,w300,q"
# the console's volume at 0: the page says it, a preview is silent
snd_fresh 0
snd_run snd_page0 "$SOUND,sSND-silent,R,w300,q"
# Sound output: MONO by default (one speaker), Right makes Stereo for
# headphones, Right again goes back to MONO. Both the card's setting and
# the /run files follow each change, so a game started now has the new mode.
snd_fresh 60
snd_run snd_mode "$SOUND,D,w200,R,w300,sSND-stereo,R,w300,sSND-mono,q"
cp "$PGROOT/boot/x7game/x7game.cfg" "$LOG/snd_mode.cfg"
cp "$PGROOT/run/x7-asound.conf" "$LOG/snd_mode.asound"
snd_fresh 60
snd_run snd_mode_on "$SOUND,D,w200,R,w300,q"
cp "$PGROOT/boot/x7game/x7game.cfg" "$LOG/snd_mode_on.cfg"
cp "$PGROOT/run/x7-asound.conf" "$LOG/snd_mode_on.asound"
# S00x7boot's grammar: a comment, a key with a leading space and a bad
# value are not settings. The last kept line wins and is the one rewritten.
snd_fresh 60
printf '# audio_mono=0\n audio_mono=0\naudio_mono=1\naudio_mono=1 2 garbage\n' \
	> "$PGROOT/boot/x7game/x7game.cfg"
snd_run snd_grammar "$SOUND,D,w200,R,w300,q"
cp "$PGROOT/boot/x7game/x7game.cfg" "$LOG/snd_grammar.cfg"
# the card's stretches (the speaker amp is on only while it plays): on
# the Sound page, once the buttons' sounds getting there have died away
# and the card has closed, the volume previewed (a cold card: the
# pre-roll first), again 0.3 s later (still playing: at once), then after
# 3.5 s (closed meanwhile: cold again, the pre-roll again)
snd_fresh 60
snd_run snd_idle "$SOUND,w3500,R,w300,R,w3500,R,w300,q"
# the launch and the return: the cartridge slides in and clicks
snd_fresh 60
snd_run snd_launch "w300,A,w1500,A,w9000,q"
# Reduce motion Max: no stage, the game starts as A's own sound plays:
# the release lets it end first (at most 0.3 s)
snd_fresh 60
snd_cfg reduce_motion=2
snd_run snd_launchmax "w300,A,w1500,A,w3000,q"
# the R36S in About (ninth): five taps open it, a press punches it
snd_fresh 60
snd_run snd_egg "w300,L1,w700,D,D,D,D,D,D,D,D,D,A,w700,D,D,D,w300,A,A,A,A,A,w1200,A,w800,q" \
    X7FE_EGG_AUTO=1
# Charge Hop: punched into playing, the autopilot jumps and collects, then
# stops (X7FE_EGG_STOP) and is hit; the game-over sound with the panel
snd_fresh 60
snd_run snd_hop "w300,L1,w700,D,D,D,D,D,D,D,D,D,A,w700,D,D,D,w300,A,A,A,A,A,w1200,A,A,A,A,A,A,A,A,A,A,w1800,A,w300,A,w9000,q" \
    X7FE_EGG_AUTO=1 X7FE_EGG_STOP=1 X7FE_EGG_OVER_MS=300
if [ "$SND_HOOKS" = 1 ]; then
	# the charger plugged in and pulled out
	snd_fresh 60
	snd_run snd_charger "w300,Wbattery=percent=50;charging=0;charger=0,w1000,Wbattery=percent=50;charging=1;charger=1,w1000,Wbattery=percent=50;charging=0;charger=0,w1000,q"
	# the in-game menu: Down, Down, A (a page), B (back), B (the game
	# goes on). It is silent by the owner's choice: the card is the
	# game's (no mixing layer shares it), so nothing of ours may open it
	# from the launch to the return. The emulator's files as
	# scenarios2.sh's fn_tree makes them
	snd_fresh 60
	SNDFN=$FE/sndfn
	[ -f "$SNDFN/fb-plain" ] ||
		{ mkdir -p "$SNDFN"; python3 -I "$PGDIR/igaux/mkpics.py" "$SNDFN" >/dev/null; }
	mkdir -p "$PGROOT/dev" "$PGROOT/share/saves/snes" \
		 "$PGROOT/sys/bus/platform/devices/1883a000.framebuffer"
	cp "$SNDFN/fb-plain" "$PGROOT/dev/fb0"
	echo off >"$PGROOT/sys/bus/platform/devices/1883a000.framebuffer/scale"
	printf 'emu=retroarch\nstate=/share/saves/snes/Mario %%d.state\ncheats=/share/cheats/x.cht\n' >"$PGROOT/run/x7-emu.info"
	: >"$PGROOT/run/x7-emu.cheats"
	mkfifo -m 600 "$PGROOT/run/x7-emu.cmd"
	snd_run snd_fn "w500,A,w1500,A,w4500,FN,!state,D,D,A,B,B,w100" \
	    X7FE_FAKE_GAME="exec python3 -I $PGDIR/igaux/fakeemu.py $PGROOT"
else
	echo "SKIP: SND: the buttons, the charger, the releases and the in-game menu (the hook lines are not in main.c and launch.c yet)"
fi

echo "== SND: the checks =="
# the committed clips are exactly what tools/sfx/mksfx.py makes
if python3 -B "$REPO/tools/sfx/mksfx.py" --check "$REPO/assets/sfx"; then
	echo "ok: SND: assets/sfx is what mksfx.py makes"
else
	echo "FAIL: SND: assets/sfx is not what mksfx.py makes"; fail=1
fi

echo "== SND: a card that never has room, and one wedged in the write =="
# sfx.c's writer (the console's build, no X7_HEADLESS) against a fake card:
# a non-blocking write gives up in a bounded time, and sfx_release() comes
# back with a driver that never returns from the write - a game must not
# wait for the sound card (the review's M4: the join had no bound)
SFXT=$X7TEST_WORK/sfxtest
mkdir -p "$SFXT"
if gcc -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$SRC" -o "$SFXT/bin" "$PGDIR/sfxtest.c" \
    -Wl,--wrap=ioctl -pthread 2>"$LOG/sfxtest.log"; then
	"$SFXT/bin" >"$LOG/sfxtest.out" 2>&1 ||
		{ echo "FAIL: sfxtest (exit $?)"; fail=1; }
	grep -E '^(ok|FAIL)' "$LOG/sfxtest.out"
	grep -q '^sfxtest: PASS' "$LOG/sfxtest.out" || fail=1
	grep -qE 'AddressSanitizer|runtime error' "$LOG/sfxtest.out" &&
		{ echo "FAIL: sanitizer in sfxtest"; fail=1; }
else
	echo "FAIL: sfxtest build"; cat "$LOG/sfxtest.log"; fail=1
fi
rm -rf "$SFXT"

SND_HOOKS=$SND_HOOKS python3 -B "$PGDIR/sound_check.py" "$LOG" "$OUT" || fail=1
if [ -n "${SND_ALONE:-}" ]; then
	echo "== sound: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
