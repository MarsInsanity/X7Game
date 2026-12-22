#!/bin/bash
# memory - Settings > Memory (mempage.c, memstat.c) on a fake /proc
# (memfix.py: an idle console of 117 MB, the frontend at ~25 MB, x7-hwmon at
# ~1 MB). memcheck.py reads the traces back:
#   - the bar's five parts add up to MemTotal in every read, and are what
#     the fixture says: PSS from smaps_rollup; RSS without it (a kernel
#     without smaps_rollup), said on the page;
#   - the rows (Memory > Processes, A on the page): the processes largest
#     first under their names (X7 Game, Hardware monitor, Controller
#     daemon, else the comm), the kernel threads one row, no zombie;
#   - /proc is read when the page opens and every 2 s while it is up, never
#     while it is closed (nor while a game runs, but for the game's own
#     status, at most every 3 s);
#   - with launch.c's hook lines (mem_game_begin, mem_note_game,
#     mem_game_end): the last game's peak (VmHWM) as the first row. Without
#     them that part is skipped, said as such.
# Snapshots MEM-*: light and dark, File cache picked, RSS. Skipped whole
# while the Settings list has no Memory entry (setpages.c). Sourced by
# pages.sh after the other scenarios, or run alone (it then builds and
# makes its own tree).
if [ -z "${PGDIR:-}" ] || ! type run >/dev/null 2>&1; then
	PGDIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
	. "$PGDIR/common.sh"
	mkdir -p "$OUT" "$LOG"
	build_asan
	MEM_ALONE=1
fi
MEMNOW='2026-12-10 10:00:00'
MEMBASE=$FE/membase
MEMCFG=share/system/x7-settings.cfg

if ! grep -q 'pd_memory' "$SRC/setpages.c"; then
	echo "SKIP: MEM: Settings > Memory (setpages.c has no Memory entry yet)"
else
	mem_fresh() {
		rm -rf "$PGROOT" "$PGSHARE"
		cp -a "$MEMBASE" "$PGROOT"
		if [ "${PG_SEPARATE:-1}" = 1 ]; then
			mv "$PGROOT/share" "$PGSHARE" &&
				ln -s "$PGSHARE" "$PGROOT/share"
		fi
		rm -rf "$PGROOT/proc"
		mkdir -p "$PGROOT/proc"
		printf '5025.37 1000.00\n' >"$PGROOT/proc/uptime"
		python3 -B "$PGDIR/memfix.py" "$PGROOT" "$@"
	}
	mem_cfg() { printf '%s\n' "$@" >>"$PGROOT/$MEMCFG"; }
	mem_run() {
		local tag=$1 toks=$2
		shift 2
		run "$tag" "$PGROOT" "$toks" X7FE_NOW="$MEMNOW" "$@"
	}
	[ -d "$MEMBASE" ] || { mktree "$MEMBASE"; chmod -R u+w "$MEMBASE"; }
	MEM_GAME=0
	grep -q 'mem_note_game' "$SRC/launch_play.c" && MEM_GAME=1
	# Settings, then Memory: the third entry, right under Storage (the
	# page slides in, 250 ms, then its bar grows, 760 ms at most)
	MEMOPEN='w300,L1,w700,D,D,A,w1200'

	echo "== MEM: Settings > Memory =="
	# open 5 s (the opening's read and two beats; the processes' page,
	# A, and back), File cache picked, back to the list and 6 s there (no
	# reads)
	mem_fresh
	mem_run mem_pss "w300,L1,w700,w2500,D,D,sMEM-settings,A,w1200,sMEM-light,A,w900,sMEM-light-list,B,w900,w2000,R,R,R,w300,sMEM-light-cache,B,w6000,q"
	mem_fresh
	mem_cfg theme=dark
	mem_run mem_dark "$MEMOPEN,sMEM-dark,R,R,R,w300,sMEM-dark-cache,A,w900,sMEM-dark-list,q"
	mem_fresh --rss
	mem_run mem_rss "$MEMOPEN,sMEM-rss,A,w900,sMEM-rss-list,q"
	# Reduce motion Mild: the bar as it ends, at once (usage.c's rule,
	# as Storage's)
	mem_fresh
	mem_cfg reduce_motion=1
	mem_run mem_rm "$MEMOPEN,sMEM-rm,q"
	if [ "$MEM_GAME" = 1 ]; then
		# a game (the fake writes its own /proc status: VmHWM 58600 kB,
		# memfix.GAME_HWM) for ~6 s, then the page
		MEMGAME='d="$MEMROOT/proc/$$"; mkdir -p "$d"; printf "Name:\tretroarch\nState:\tS (sleeping)\nPPid:\t1\nVmSize:\t   90000 kB\nVmHWM:\t   58600 kB\nVmRSS:\t   50000 kB\n" >"$d/status"; sleep 6; rm -rf "$d"'
		for th in light dark; do
			mem_fresh
			[ $th = dark ] && mem_cfg theme=dark
			mem_run mem_game$([ $th = dark ] && echo _dark) \
			    "w500,A,w1500,A,w14000,L1,w700,D,D,A,w1200,sMEM-game-$th,A,w900,sMEM-game-$th-list,q" \
			    MEMROOT="$PGROOT" X7FE_FAKE_GAME="$MEMGAME"
		done
	fi
	echo "== MEM: the checks =="
	python3 -B "$PGDIR/memcheck.py" "$LOG" "$MEM_GAME" || fail=1
fi
if [ -n "${MEM_ALONE:-}" ]; then
	echo "== memory: $([ "$fail" -eq 0 ] && echo PASS || echo FAIL) =="
	exit "$fail"
fi
