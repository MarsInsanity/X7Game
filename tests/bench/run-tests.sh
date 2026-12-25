#!/bin/bash
# The performance harness (docs/PERF-HARNESS.md): x7-perfstat (a host build:
# error paths, exit statuses, and the counting itself where the machine has
# usable counters; the MIPS build under qemu where perf_event_open does not
# exist) and x7-bench (JSON shape, statistics, refusals, the frontend pause,
# file transfer on the loopback) against a stub RetroArch. x7-bench runs
# under sh, dash and BusyBox ash with BusyBox's own applets, as on the
# console, when they are at hand. The gadget's NCM function is tested in
# tests/boot/run-tests.sh.
#
#   tests/bench/run-tests.sh
#   X7_BUSYBOX=<path>      a plain busybox (default: busybox on PATH; empty
#                          means tests/lib/common.sh rejected that one and
#                          the BusyBox pass is skipped)
#   X7_BUSYBOX_NC=<path>   a busybox with nc -s (CONFIG_NC_110_COMPAT, as the
#                          console's; default ~/x7build/busybox-nc/root/usr/bin/busybox)
#   X7_TEST_RETROARCH=<p>  also run x7-bench against this real RetroArch (a
#                          host build of the patched tree) with tests/bench/stubcore.c
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
OVL=$REPO/br2-external/board/r36sx/overlay
PERFSTAT_SRC=$REPO/br2-external/package/x7-hwmon/src/x7-perfstat.c
BENCH=$OVL/usr/bin/x7-bench
WORK=$(mktemp -d "${TMPDIR:-/tmp}/x7bench-tests.XXXXXX")
[ "${X7TEST_KEEP:-0}" = 1 ] || trap 'rm -rf "$WORK"; kill $(jobs -p) 2> /dev/null' EXIT
rc=0
pass=0
failn=0
SHN=host
ok() { pass=$((pass + 1)); echo "ok   [$SHN] $*"; }
bad() { failn=$((failn + 1)); rc=1; echo "FAIL [$SHN] $*"; }
check() {
	local name=$1
	shift
	if "$@"; then ok "$name"; else bad "$name"; fi
}
skip() { echo "skip [$SHN] $*"; }

# no global process lookup (pidof/pkill/pgrep by a common name) may find or
# touch another suite's processes when suites run in parallel: x7-bench is
# pointed at this suite's own fakes by pid file, exe path and game names
# (check: the only name-based lookups are the fakes' own unique ones)

# the JSON lines of a file, an expression over L (a list of dicts)
pj() {	# pj <file> <python expression>
	python3 -I -c 'import json, sys
L = [json.loads(l) for l in open(sys.argv[1]) if l.strip()]
sys.exit(0 if eval(sys.argv[2]) else 1)' "$1" "$2" 2> "$WORK/pj.err" || { cat "$WORK/pj.err" >&2; return 1; }
}

# --- builds -------------------------------------------------------------------
PS=$WORK/x7-perfstat
if gcc -std=gnu11 -Wall -Wextra -Werror -O2 -o "$PS" "$PERFSTAT_SRC" -lm 2> "$WORK/ps.err"; then
	ok "x7-perfstat builds for the host without warnings"
else
	cat "$WORK/ps.err"
	bad "x7-perfstat host build"
	exit 1
fi
PSMIPS=
if command -v mipsel-linux-gnu-gcc > /dev/null; then
	if mipsel-linux-gnu-gcc -std=gnu11 -Wall -Wextra -Werror -O2 -mips32r2 -static -o "$WORK/x7-perfstat-mips" \
		"$PERFSTAT_SRC" -lm 2> "$WORK/psm.err"; then
		ok "x7-perfstat cross-compiles for MIPS without warnings"
		PSMIPS=$WORK/x7-perfstat-mips
	else
		cat "$WORK/psm.err"
		bad "x7-perfstat MIPS build"
	fi
fi
mkdir -p "$WORK/fake"
cat > "$WORK/argv0.c" <<'EOF'
#include <unistd.h>
/* argv0 FIRSTWORD PROGRAM: run PROGRAM with FIRSTWORD as its first word (a
 * test process that looks like one of an app's own, under /share/apps) */
int main(int argc, char **argv)
{
	if (argc < 3)
		return 2;
	execv(argv[2], &argv[1]);
	return 127;
}
EOF
cat > "$WORK/work.c" <<'EOF'
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
/* work N: N million loop iterations; touch N: N pages written */
int main(int argc, char **argv)
{
	volatile unsigned long s = 0;
	unsigned long i, n = argc > 2 ? strtoul(argv[2], NULL, 10) : 0;

	if (argc > 1 && argv[1][0] == 't') {
		char *p = mmap(NULL, n * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

		for (i = 0; i < n; i++)
			p[i * 4096] = 1;
		return 0;
	}
	for (i = 0; i < n * 1000000UL; i++)
		s += i;
	return (int)(s & 0);
}
EOF
cat > "$WORK/sleeper.c" <<'EOF'
#include <unistd.h>
int main(void) { sleep(120); return 0; }
EOF
# The fakes are found by their own names and paths only, never by a name that
# another suite running at the same time may use too (a test build of the
# frontend is also called x7-frontend, and pidof would find it).
FAKE_RA=$WORK/fake/x7bt-ra-$$
FAKE_FE=$WORK/fake/x7-frontend
gcc -O2 -o "$WORK/work" "$WORK/work.c" && gcc -O2 -o "$FAKE_RA" "$WORK/sleeper.c" &&
	gcc -O2 -o "$WORK/argv0" "$WORK/argv0.c" &&
	cp "$FAKE_RA" "$FAKE_FE" && FAKE_FE=$(readlink -f "$FAKE_FE") || { echo "cannot build the helpers"; exit 1; }
# denyperf: perf_event_open() refused with a given errno, on any machine;
# x7nc: nc -l -s / nc HOST PORT / netstat -ltn where BusyBox has no nc -s
DENY=$WORK/denyperf
mkdir -p "$WORK/shim"
gcc -std=gnu11 -Wall -Wextra -O2 -o "$DENY" "$HERE/denyperf.c" &&
	gcc -std=gnu11 -Wall -Wextra -O2 -o "$WORK/shim/x7nc" "$HERE/x7nc.c" ||
	{ echo "cannot build denyperf/x7nc"; exit 1; }

# --- x7-perfstat ---------------------------------------------------------------
SHN=perfstat
"$PS" --list > "$WORK/list.json"
ST=$?
check "PS-1 --list is JSON and names every event" \
	pj "$WORK/list.json" 'all(k in L[0]["events"] for k in ["cycles","instructions","branch_misses","l1i_miss","l1d_miss","l1i_access","l1d_access"])'

"$PS" > /dev/null 2>&1
ST=$?
check "PS-2 no command: exit 2" eval '[ $ST = 2 ]'
"$PS" --events nonsense -- true > /dev/null 2>&1
ST=$?
check "PS-2 an unknown event: exit 2" eval '[ $ST = 2 ]'
"$PS" --raw 'a b=0x1' -- true > /dev/null 2>&1
ST=$?
check "PS-2 a bad --raw name: exit 2" eval '[ $ST = 2 ]'
"$PS" --raw x=0x4000 -- true > /dev/null 2>&1
ST=$?
check "PS-2 a --raw number out of range: exit 2" eval '[ $ST = 2 ]'

"$PS" --best-effort -- sh -c 'exit 7' > "$WORK/o.json" 2> /dev/null
ST=$?
check "PS-3 the command's exit status is the tool's" eval '[ $ST = 7 ]'
check "PS-3 ...and is in the JSON" pj "$WORK/o.json" 'L[0]["exit"] == 7 and L[0]["tool"] == "x7-perfstat"'
"$PS" --best-effort -- /nonexistent/prog > "$WORK/o.json" 2> "$WORK/o.err"
ST=$?
check "PS-3 a command that cannot be run: 127 and a message" eval '[ $ST = 127 ] && grep -q "cannot run" "$WORK/o.err"'

# The kernel refuses, on any machine: a seccomp filter makes perf_event_open
# fail with the errno a real kernel gives (denyperf.c), so that these paths
# do not depend on the runner's perf_event_paranoid or PMU.
# ENOSYS: a kernel without CONFIG_PERF_EVENTS
rm -f "$WORK/ran"
"$DENY" 38 "$PS" -- sh -c 'echo ran > '"$WORK/ran" > "$WORK/o.json" 2> "$WORK/o.err"
ST=$?
check "PS-4 no perf_event_open: exit 4" eval '[ $ST = 4 ]'
check "PS-4 ...the command is not run" test ! -e "$WORK/ran"
check "PS-4 ...the JSON says why, in words" \
	pj "$WORK/o.json" '"error" in L[0] and "CONFIG_PERF_EVENTS" in L[0]["error"] and L[0]["errno_name"] == "ENOSYS"'
check "PS-4 ...and so does stderr" grep -q 'no perf_event_open' "$WORK/o.err"
"$DENY" 38 "$PS" --best-effort -- sh -c 'echo ran > '"$WORK/ran" > "$WORK/o.json" 2> /dev/null
ST=$?
check "PS-4 --best-effort: the command runs, exit 0, counters empty" \
	eval '[ $ST = 0 ] && [ -e "$WORK/ran" ]'
check "PS-4 ...and the JSON has a note and every counter missing" \
	pj "$WORK/o.json" 'L[0]["counters"] == {} and len(L[0]["counters_missing"]) >= 8 and len(L[0]["notes"]) == 1'
# the MIPS build, under qemu-user (no perf_event_open there either), where the CI runner has it
if [ -n "$PSMIPS" ] && command -v qemu-mipsel-static > /dev/null; then
	# a time limit and -k 5: qemu-user has been seen to ignore a SIGTERM
	# for over an hour, so the SIGKILL after 5 s is what ends it
	timeout -k 5 60 qemu-mipsel-static "$PSMIPS" --best-effort -- true \
		> "$WORK/o.json" 2> /dev/null
	ST=$?
	if [ $ST = 124 ] || [ $ST = 137 ]; then
		bad "PS-4 the MIPS build under qemu: hung, killed after 60 s (and 5 more)"
	elif [ $ST != 0 ]; then
		bad "PS-4 the MIPS build under qemu: exit $ST"
	else
		check "PS-4 the MIPS build: counters missing, and the PMU named mips/74K" \
			pj "$WORK/o.json" 'L[0]["counters"] == {} and L[0]["pmu"] == "mips/74K"'
	fi
	# and nothing of it survives the timeout (the path is this run's own,
	# so no other suite's process can match)
	check "PS-4 ...and no qemu of the run outlives it" \
		eval '! pgrep -f -- "$PSMIPS" > /dev/null'
else
	echo "note: PS-4 on the MIPS build not run: no mipsel-linux-gnu-gcc or qemu-mipsel-static here"
fi

# EACCES: perf_event_paranoid
par=$(cat /proc/sys/kernel/perf_event_paranoid 2> /dev/null || echo -99)
"$DENY" 13 "$PS" -- true > "$WORK/o.json" 2> "$WORK/o.err"
ST=$?
check "PS-5 refused as by perf_event_paranoid ($par): exit 4, and says to run as root or lower it" \
	eval '[ $ST = 4 ] && grep -q "perf_event_paranoid is $par: run as root or lower it" "$WORK/o.err"'
check "PS-5 ...in the JSON too" pj "$WORK/o.json" 'L[0]["errno_name"] == "EACCES" and "run as root or lower it" in L[0]["error"]'
# EINVAL: this CPU has no such counter
"$DENY" 22 "$PS" --best-effort -- true > "$WORK/o.json" 2> /dev/null
check "PS-5 a counter the CPU does not have: reported with the reason, exit 0" \
	pj "$WORK/o.json" 'L[0]["exit"] == 0 and L[0]["counters"] == {} and all("no hardware performance counters" in v for v in L[0]["counters_missing"].values())'

# counting: software events work without a PMU, where the kernel allows them
"$PS" --user --events page_faults,task_clock_ns -- "$WORK/work" touch 3000 > "$WORK/o.json" 2> "$WORK/o.err"
ST=$?
if [ $ST = 0 ]; then
	check "PS-6 page_faults counts the pages a program touches" \
		pj "$WORK/o.json" 'L[0]["counters"]["page_faults"] >= 3000 and L[0]["counters"]["page_faults"] < 4000'
	check "PS-6 counter_detail has enabled/running and says it was not scaled" \
		pj "$WORK/o.json" 'L[0]["counter_detail"]["page_faults"]["scaled"] is False and L[0]["counter_detail"]["page_faults"]["enabled_ns"] > 0'
	check "PS-6 task_clock_ns agrees with user+sys time" \
		pj "$WORK/o.json" 'abs(L[0]["counters"]["task_clock_ns"] / 1e9 - (L[0]["user_s"] + L[0]["sys_s"])) < 0.05'
else
	# this runner's kernel refuses software events too (a high
	# perf_event_paranoid): then the tool must say so, not crash
	check "PS-6 software events refused by this kernel: exit 4 and a reason in words" \
		eval '[ $ST = 4 ] && pj "$WORK/o.json" "L[0][\"errno_name\"] in [\"EACCES\", \"EPERM\", \"ENOSYS\", \"ENOENT\", \"EINVAL\", \"EOPNOTSUPP\"] and len(L[0][\"error\"]) > 20"'
fi

# counting: the instruction count of known work, where the machine has counters
ins() {	# ins <millions of iterations> -> instructions (user only), or nothing
	"$PS" --user --events instructions -- "$WORK/work" spin "$1" 2> /dev/null |
		python3 -I -c 'import json, sys; print(json.load(sys.stdin)["counters"]["instructions"])' 2> /dev/null
}
i1=$(ins 10)
i2=$(ins 20)
i3=$(ins 30)
if [ -n "$i1" ] && [ -n "$i2" ] && [ -n "$i3" ] && [ "$i1" -gt 1000000 ]; then
	# the cost of one iteration is the same wherever it is measured
	check "PS-7 instructions: 10M more iterations cost the same 10M more instructions (within 2%)" \
		python3 -I -c 'import sys; a, b, c = map(int, sys.argv[1:4]); d1, d2 = b - a, c - b
sys.exit(0 if d1 > 10_000_000 and abs(d1 - d2) < 0.02 * d1 else 1)' "$i1" "$i2" "$i3"
	check "PS-7 ...and 3 to 12 instructions an iteration (a compiled loop)" \
		python3 -I -c 'import sys; a, b = map(int, sys.argv[1:3]); sys.exit(0 if 3 <= (b - a) / 10e6 <= 12 else 1)' "$i1" "$i2"
	"$PS" --user --events cycles,instructions -- "$WORK/work" spin 20 > "$WORK/o.json" 2> /dev/null
	check "PS-7 cycles and IPC are there and sane" \
		pj "$WORK/o.json" 'L[0]["counters"]["cycles"] > 1e7 and 0.1 < L[0]["derived"]["ipc"] < 8'
else
	# no hardware counters for a user process here (a VM, or
	# perf_event_paranoid): the tool still runs the command and says why
	"$PS" --best-effort --user --events cycles,instructions -- "$WORK/work" spin 5 > "$WORK/o.json" 2> /dev/null
	ST=$?
	check "PS-7 no usable hardware counters: the command still runs (exit 0)" eval '[ $ST = 0 ]'
	check "PS-7 ...cycles and instructions each have a value or a reason" \
		pj "$WORK/o.json" 'all(k in L[0]["counters"] or L[0]["counters_missing"].get(k) for k in ["cycles", "instructions"])'
fi

# more events than counters: every one has a value or a reason, whatever the machine
"$PS" --best-effort --user --events cycles,instructions,branches,branch_misses,l1i_access,l1i_miss,l1d_access,l1d_miss \
	-- "$WORK/work" spin 60 > "$WORK/o.json" 2> /dev/null
check "PS-8 every counter has a value or a reason" \
	pj "$WORK/o.json" 'all(k in L[0]["counters"] or k in L[0]["counters_missing"] for k in ["cycles","instructions","branches","branch_misses","l1i_access","l1i_miss","l1d_access","l1d_miss"])'
if pj "$WORK/o.json" 'L[0].get("counters", {}).get("cycles", 0) > 0' 2> /dev/null; then
	# multiplexed on a PMU: scaled counters say so
	check "PS-8 a scaled counter says scaled and keeps raw, enabled and running" \
		pj "$WORK/o.json" 'all(d["scaled"] == (0 < d["running_ns"] < d["enabled_ns"]) and d["value"] >= d["raw"] for d in L[0]["counter_detail"].values())'
fi

# an event that does not exist on the machine is reported, not fatal; with
# --best-effort that holds whatever else the kernel refuses (a CI runner that
# allows nothing: every counter is then reported missing, the command runs)
"$PS" --best-effort --user --events page_faults --raw bogus=0x3ff -- true > "$WORK/o.json" 2> /dev/null
ST=$?
check "PS-9 a raw event: exit 0 ..." eval '[ $ST = 0 ]'
check "PS-9 ...counted or reported missing with a reason, never lost" \
	pj "$WORK/o.json" '"bogus" in L[0]["counters"] or L[0]["counters_missing"].get("bogus")'
"$DENY" 22 "$PS" --best-effort --events page_faults --raw bogus=0x3ff -- true > "$WORK/o.json" 2> /dev/null
check "PS-9 ...and when the kernel refuses everything: missing, with the reason" \
	pj "$WORK/o.json" '"bogus" in L[0]["counters_missing"] and "page_faults" in L[0]["counters_missing"]'

# a TERM for x7-perfstat goes to the command, and the report still comes
"$PS" --best-effort -- sh -c 'trap "exit 9" TERM; while :; do sleep 0.1; done' > "$WORK/o.json" 2> /dev/null &
psp=$!
sleep 0.6
kill -TERM "$psp"
wait "$psp"
ST=$?
check "PS-10 SIGTERM is passed to the command (its exit 9 is the tool's) ..." eval '[ $ST = 9 ]'
check "PS-10 ...and the JSON is written" pj "$WORK/o.json" 'L[0]["exit"] == 9'

# --- x7-bench -------------------------------------------------------------------
# X7_BUSYBOX is set and empty when tests/lib/common.sh (or the caller)
# rejected the BusyBox here for running its own applets before the PATH:
# ${X7_BUSYBOX:-...} would treat that as unset and adopt the very binary the
# suite refused, and its applets would bypass this suite's stubs
BB=${X7_BUSYBOX-$(command -v busybox || true)}
[ -n "${X7_BUSYBOX_IGNORED:-}" ] && BB=
BBNC=${X7_BUSYBOX_NC:-$HOME/x7build/busybox-nc/root/usr/bin/busybox}
[ -x "$BBNC" ] || BBNC=
SHELLS="sh dash"
[ -n "$BB" ] && SHELLS="$SHELLS busybox"
TOOLS="awk cat cp cut df grep head kill ln mkdir mktemp mountpoint mv pidof printf readlink rm rmdir sed setsid sha256sum sleep tail timeout tr wc"
PORT=$((20000 + $$ % 3000))
BASE_T=$WORK/b
NC=$WORK/shim/nc
NETSTAT=$WORK/shim/netstat
if [ -n "$BBNC" ]; then
	ln -s "$BBNC" "$NC"
	ln -s "$BBNC" "$NETSTAT"
else
	ln -s x7nc "$NC"
	ln -s x7nc "$NETSTAT"
fi

# one fake console: $T, a stub RetroArch and perfstat, the tools
new_env() {
	T=$BASE_T.$1
	rm -rf "$T"
	mkdir -p "$T"/bench "$T"/alt "$T"/run "$T"/sys/retroarch "$T"/tmp "$T"/bin
	for t in $TOOLS; do
		if [ "$SHN" = busybox ]; then
			ln -s "${BBNC:-$BB}" "$T/bin/$t"
		elif p=$(command -v "$t"); then
			ln -s "$p" "$T/bin/$t"
		fi
	done
	# nc and netstat as the console has them (the host's nc has other
	# options): BusyBox's own where it has nc -s, else x7nc, in every mode;
	# and BusyBox's timeout: coreutils' puts what it runs in a group of its
	# own, which the console's does not
	ln -s "$NC" "$T/bin/nc"
	ln -s "$NETSTAT" "$T/bin/netstat"
	[ -n "${BBNC:-$BB}" ] && ln -sf "${BBNC:-$BB}" "$T/bin/timeout"
	echo rom > "$T/bench/rom.bin"
	echo core > "$T/bench/core.so"
	echo state > "$T/bench/rom.state"
	echo "frames=1" > "$T/sys/retroarch/retroarch-core-options.cfg"
	cat > "$T/ra" <<EOF
#!/bin/sh
# a RetroArch stand-in: logs, then prints the timing line the patch prints
T=$T
N=; CFG=; ES=none
while [ \$# -gt 0 ]; do
	case "\$1" in
	--config) CFG=\$2; shift ;;
	--max-frames) N=\$2; shift ;;
	--entryslot) ES=\$2; shift ;;
	-L) shift ;;
	esac
	shift
done
echo \$\$ > \$T/ra.pid
n=\$(cat \$T/count 2>/dev/null || echo 0)
n=\$((n + 1))
echo \$n > \$T/count
fp=\$(cat \$T/frontend.pid 2>/dev/null)
fs=-
test -n "\$fp" && fs=\$(sed 's/^.*) //' /proc/\$fp/stat 2>/dev/null | cut -c1)
echo "run \$n frames=\$N entry=\$ES nosync=\${X7FB_NOSYNC:-} bench=\${X7_BENCH:-} frontend=\$fs" >> \$T/ra.log
cp "\$CFG" \$T/last.cfg
ls=\$(sed -n 's/^savestate_directory = "\(.*\)"/\1/p' \$CFG)
test -e "\$ls/rom.state" && echo "state-link ok" >> \$T/ra.log
test -e \$T/ra.sleep && sleep \$(cat \$T/ra.sleep)
test "\$(cat \$T/failrun 2>/dev/null)" = "\$n" && { echo "boom" >&2; exit 1; }
test -e \$T/failall && { echo "boom" >&2; exit 1; }
sec=\$(sed -n "\${n}p" \$T/seconds.list 2>/dev/null)
test -z "\$sec" && sec=0.5
test -e \$T/notiming || echo "[X7 bench] frames=\$((N - 1)) seconds=\$sec cpu=\$sec" >&2
exit 0
EOF
	chmod +x "$T/ra"
	cat > "$T/perfstat" <<EOF
#!/bin/sh
OUT=; while [ \$# -gt 0 ]; do
	case "\$1" in -o) OUT=\$2; shift ;; --best-effort) ;; --) shift; break ;; esac
	shift
done
fr=; prev=; for a in "\$@"; do test "\$prev" = --max-frames && fr=\$a; prev=\$a; done
"\$@"; rc=\$?
cy=\$((1000000 + fr * 50000)); in=\$((500000 + fr * 25000))
printf '{"tool":"x7-perfstat","version":1,"command":"x","exit":0,"counters":{"cycles":%s,"instructions":%s},"counter_detail":{},"counters_missing":{"l1i_miss":"EINVAL: no"},"notes":[]}\n' \$cy \$in > "\$OUT"
exit \$rc
EOF
	chmod +x "$T/perfstat"
}

benv() {	# the environment x7-bench runs in (NOBD=1: no X7_BENCH_DIR, as on a console without X7DATA)
	BENV=(env -i PATH="$T/bin" HOME="$T" X7_BENCH_ALT="$T/alt" X7_BENCH_RA="$T/ra"
		X7_BENCH_PERFSTAT="${PSTUB:-$T/perfstat}" X7_BENCH_RUN="$T/run" X7_BENCH_SYS="$T/sys"
		X7_BENCH_TMP="$T/tmp" X7_BENCH_BIND=127.0.0.1 X7_BENCH_BIOS="$T"
		X7_BENCH_GAME_NAMES="${FAKE_RA##*/}" X7_BENCH_FRONTEND_PIDFILE="$T/frontend.pid"
		X7_BENCH_FRONTEND_EXE="$FAKE_FE")
	[ -n "${NOBD:-}" ] || BENV+=(X7_BENCH_DIR="$T/bench")
}

bench() {	# bench <args>: x7-bench in the fake console, stdout to $T/out, stderr to $T/err
	benv
	"${BENV[@]}" $SHC "$BENCH" "$@" > "$T/out" 2> "$T/err"
	ST=$?
	return 0
}

# sigrun <signal> <marker in stdout> <args>: x7-bench started with the
# default SIGINT (a foreground job of the serial shell), sent the signal once
# the marker shows; prints its exit status
sigrun() {
	local sig=$1 mark=$2
	shift 2
	benv
	python3 -I "$HERE/sigrun.py" "$sig" "$mark" "$T/out" "$T/err" "${BENV[@]}" $SHC "$BENCH" "$@"
}

t_bench() {
	new_env run
	echo "1.0 2.0 4.0" | tr ' ' '\n' > "$T/seconds.list"
	bench --core core.so --content rom.bin --frames 300 --repeat 3
	check "BN-1 a run: exit 0" eval '[ $ST = 0 ]'
	check "BN-1 three run lines and a summary, all JSON" \
		pj "$T/out" 'len(L) == 4 and [d.get("run") for d in L[:3]] == [1,2,3] and L[3].get("summary") is True'
	check "BN-1 a run line: frames, seconds, fps, cpu, timing, exit" \
		pj "$T/out" 'L[0]["frames"] == 299 and L[0]["seconds"] == 1.0 and abs(L[0]["fps"] - 299.0) < 0.01 and L[0]["cpu_seconds"] == 1.0 and L[0]["timing"] == "runloop" and L[0]["exit"] == 0'
	check "BN-1 the core and content are resolved to full paths" \
		pj "$T/out" 'L[0]["core"].endswith("/bench/core.so") and L[0]["content"].endswith("/bench/rom.bin")'
	check "BN-2 the summary: median, min, max, stddev of fps (299, 149.5, 74.75)" \
		python3 -I -c 'import json, statistics, sys
s = [json.loads(l) for l in open(sys.argv[1])][-1]["fps"]
v = [299 / 1.0, 299 / 2.0, 299 / 4.0]
ok = abs(s["median"] - 149.5) < 0.01 and abs(s["min"] - 74.75) < 0.01 and abs(s["max"] - 299.0) < 0.01 \
	and abs(s["stddev"] - statistics.stdev(v)) < 0.02
sys.exit(0 if ok else 1)' "$T/out"
	check "BN-2 ...and of seconds" \
		pj "$T/out" 'L[3]["seconds"]["median"] == 2.0 and L[3]["seconds"]["min"] == 1.0 and L[3]["seconds"]["max"] == 4.0'
	check "BN-2 runs=3 failed=0, the request is echoed" \
		pj "$T/out" 'L[3]["runs"] == 3 and L[3]["failed"] == 0 and L[3]["frames"] == 300 and L[3]["state"] is False and L[3]["present"] is False and L[3]["timing"] == "runloop"'
	check "BN-3 the system block: clock, battery, memory, kernel..." \
		pj "$T/out" 'all(k in L[3]["system"] for k in ["nzclk_mhz","cpufreq_khz","battery","temp_c","mem_available_kb","loadavg","kernel","version","fb_hwscale","pmu"])'
	check "BN-4 RetroArch ran three times with the timing switch on and no vsync skipping" \
		eval '[ "$(grep -c "^run " "$T/ra.log")" = 3 ] && grep -q "bench=1" "$T/ra.log" && grep -q "entry=none" "$T/ra.log"'
	check "BN-4 the config: null drivers, no vsync, no sync, nothing saved" \
		eval 'grep -qx "video_driver = \"null\"" "$T/last.cfg" && grep -qx "audio_driver = \"null\"" "$T/last.cfg" &&
		grep -qx "input_driver = \"null\"" "$T/last.cfg" && grep -qx "video_vsync = \"false\"" "$T/last.cfg" &&
		grep -qx "audio_sync = \"false\"" "$T/last.cfg" && grep -qx "config_save_on_exit = \"false\"" "$T/last.cfg" &&
		grep -qx "fastforward_ratio = \"0.000000\"" "$T/last.cfg"'
	check "BN-4 saves and states go to the scratch folder, not the card" \
		eval 'grep "^savefile_directory\|^savestate_directory\|^screenshot_directory\|^cache_directory" "$T/last.cfg" | grep -q "$T/tmp/x7-bench\." &&
		! grep -E "^(savefile|savestate|screenshot|cache)_directory = \"/share" "$T/last.cfg"'
	check "BN-4 the scratch folder and the lock are gone afterwards" \
		eval '[ -z "$(ls "$T/tmp")" ] && [ ! -e "$T/run/x7-bench.lock" ]'
	check "BN-4 nothing was written next to the cores and ROMs" \
		eval '[ "$(ls "$T/bench" | tr "\n" " ")" = "core.so rom.bin rom.state " ]'

	# the user's core options are used (a copy)
	new_env opts
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "BN-5 core options: the user's file is the config's core_options_path (a copy)" \
		eval 'grep -q "^core_options_path = \"$T/tmp/x7-bench\..*/core-options.cfg\"" "$T/last.cfg"'

	# --state, --present
	new_env state
	bench --core core.so --content rom.bin --state rom.state --frames 100 --repeat 1 --present
	check "BN-6 --state: --entryslot 0 and the state is where RetroArch looks for it" \
		eval 'grep -q "entry=0" "$T/ra.log" && grep -qx "state-link ok" "$T/ra.log"'
	check "BN-6 --present: the x7fb driver and X7FB_NOSYNC" \
		eval 'grep -qx "video_driver = \"x7fb\"" "$T/last.cfg" && grep -q "nosync=1" "$T/ra.log"'
	check "BN-6 ...and the summary says state and present" pj "$T/out" 'L[-1]["state"] is True and L[-1]["present"] is True'

	# a name is found in the bench folder, then the other, a path is taken as is
	new_env names
	mv "$T/bench/core.so" "$T/alt/core.so"
	bench --core core.so --content "$T/bench/rom.bin" --frames 50 --repeat 1
	check "BN-7 with the data partition (X7_BENCH_DIR) only its folder is searched: a core in the RAM folder is not found" \
		eval '[ $ST = 1 ]'
	NOBD=1 bench --core core.so --content "$T/bench/rom.bin" --frames 50 --repeat 1
	check "BN-7 without it the RAM folder is the one used; a path is taken as given" \
		pj "$T/out" 'L[0]["core"].endswith("/alt/core.so") and L[0]["content"].endswith("/bench/rom.bin")'
	NOBD=1 bench --info
	check "BN-7 --info says RAM then" pj "$T/out" 'L[0]["storage"] == "RAM" and L[0]["dir"].endswith("/alt")'
	mv "$T/alt/core.so" "$T/bench/core.so"
	bench --core nothere.so --content rom.bin
	check "BN-7 a missing core: exit 1, JSON error" eval '[ $ST = 1 ] && pj "$T/out" "\"not found\" in L[0][\"error\"]"'
	bench --core core.so --content rom.bin --frames abc
	check "BN-7 bad --frames: exit 2" eval '[ $ST = 2 ]'
	bench --core core.so --content rom.bin --repeat 99
	check "BN-7 --repeat above 20: exit 2" eval '[ $ST = 2 ]'
	bench --content rom.bin
	check "BN-7 no --core: exit 2" eval '[ $ST = 2 ]'
	bench --bogus
	check "BN-7 an unknown option: exit 2" eval '[ $ST = 2 ]'
	# an option whose value is missing: the JSON error, not a shell abort
	bench --core core.so --content rom.bin --log
	check "BN-7 --log without a file: exit 2, JSON error" \
		eval '[ $ST = 2 ] && pj "$T/out" "L[0][\"error\"] == \"--log wants a file\""'
	bench --core
	check "BN-7 --core without a core: exit 2, JSON error" \
		eval '[ $ST = 2 ] && pj "$T/out" "L[0][\"error\"] == \"--core wants a core file\""'
	bench --core core.so --content
	check "BN-7 --content without a ROM: exit 2, JSON error" \
		eval '[ $ST = 2 ] && pj "$T/out" "L[0][\"error\"] == \"--content wants a ROM\""'
	bench --core core.so --content rom.bin --state
	check "BN-7 --state without a file: exit 2, JSON error" \
		eval '[ $ST = 2 ] && pj "$T/out" "L[0][\"error\"] == \"--state wants a state file\""'

	# counters: the baseline is subtracted, per frame
	new_env counters
	bench --core core.so --content rom.bin --frames 300 --repeat 2 --counters
	check "BN-8 --counters: a baseline line, run lines with counters, a summary" \
		pj "$T/out" 'L[0].get("baseline") is True and L[1]["counters"]["cycles"] == 16000000 and L[3].get("summary") is True'
	check "BN-8 counters_per_frame: (run - baseline) / frames: exactly 50000 cycles a frame" \
		pj "$T/out" 'abs(L[3]["counters_per_frame"]["cycles"] - 50000) < 1 and abs(L[3]["counters_per_frame"]["instructions"] - 25000) < 1'
	check "BN-8 derived IPC 0.5 and the missing counter listed" \
		pj "$T/out" 'abs(L[3]["derived_per_frame"]["ipc"] - 0.5) < 0.001 and L[3]["counters_missing"] == ["l1i_miss"]'
	PSTUB=/nonexistent bench --core core.so --content rom.bin --frames 300 --repeat 1 --counters
	check "BN-8 no x7-perfstat: the timings still come, no counters, no baseline line" \
		eval '[ $ST = 0 ] && pj "$T/out" "len(L) == 2 and \"counters\" not in L[0] and \"counters_per_frame\" not in L[-1]"'
	PSTUB=$PS bench --core core.so --content rom.bin --frames 300 --repeat 1 --counters
	check "BN-8 with the real x7-perfstat (counters or not): valid JSON, exit 0" \
		eval '[ $ST = 0 ] && pj "$T/out" "L[-1].get(\"summary\") is True"'

	# no timing line (an older RetroArch): the wall time, marked
	new_env wall
	: > "$T/notiming"
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "BN-9 no timing line: wall time, \"timing\":\"wall\"" \
		pj "$T/out" 'L[0]["timing"] == "wall" and L[0]["frames"] == 100 and L[1]["timing"] == "wall"'

	# failures
	new_env fail
	echo 2 > "$T/failrun"
	bench --core core.so --content rom.bin --frames 100 --repeat 3
	check "BN-10 one failing run: it is reported, the others count, exit 0" \
		eval '[ $ST = 0 ] && pj "$T/out" "\"error\" in L[1] and L[1][\"exit\"] == 1 and L[-1][\"runs\"] == 2 and L[-1][\"failed\"] == 1"'
	check "BN-10 ...with what RetroArch said" pj "$T/out" '"boom" in L[1]["error"]'
	: > "$T/failall"
	bench --core core.so --content rom.bin --frames 100 --repeat 2
	check "BN-10 every run failing: exit 1" eval '[ $ST = 1 ] && pj "$T/out" "L[-1][\"runs\"] == 0 and L[-1][\"failed\"] == 2"'

	# --log keeps what RetroArch said
	new_env log
	bench --core core.so --content rom.bin --frames 100 --repeat 2 --log "$T/ra.stderr"
	check "BN-11 --log FILE: RetroArch's stderr, per run" \
		eval 'grep -q "^== run 2" "$T/ra.stderr" && grep -q "X7 bench" "$T/ra.stderr"'
}

t_refuse() {
	new_env refuse
	"$FAKE_RA" &
	local ra=$!
	sleep 0.2
	bench --core core.so --content rom.bin --frames 100
	check "RF-1 RetroArch running: exit 3, a JSON error, nothing started" \
		eval '[ $ST = 3 ] && pj "$T/out" "L[0][\"error\"] == \"a game is running\" and len(L) == 1" && [ ! -e "$T/ra.log" ]'
	kill "$ra" 2> /dev/null
	wait "$ra" 2> /dev/null
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "RF-1 ...and it runs when the game has ended" eval '[ $ST = 0 ] && [ -e "$T/ra.log" ]'

	new_env refuse2
	# A user app or port: x7-launch's x7-sandbox pid, or a process of the
	# app's own under /share/apps (what x7-sandbox starts when x7-launch
	# had to give the session away).
	cp "$FAKE_RA" "$WORK/fake/x7-sandbox"
	"$WORK/fake/x7-sandbox" &
	local app=$!
	sleep 0.2
	echo "$app" > "$T/run/x7-app.pid"
	bench --core core.so --content rom.bin --frames 100
	check "RF-2 a user app running (x7-app.pid names a live x7-sandbox): exit 3" \
		eval '[ $ST = 3 ] && pj "$T/out" "L[0][\"error\"] == \"an app is running\"" && [ ! -e "$T/ra.log" ]'
	kill "$app" 2> /dev/null
	wait "$app" 2> /dev/null

	cp "$FAKE_RA" "$WORK/fake/sleeper9"
	"$WORK/argv0" /share/apps/retroarch/x7demo "$WORK/fake/sleeper9" &
	app=$!
	sleep 0.2
	echo "$app" > "$T/run/x7-app.pid"
	bench --core core.so --content rom.bin --frames 100
	check "RF-2 an app process of its own under /share/apps: exit 3" \
		eval '[ $ST = 3 ] && pj "$T/out" "L[0][\"error\"] == \"an app is running\""'
	kill "$app" 2> /dev/null
	wait "$app" 2> /dev/null

	# The pid file's number reused by a process that is not the app (a
	# daemon, say): its cmdline is neither x7-sandbox nor under /share/apps,
	# so no refusal - before, a benchmark was refused for as long as that
	# process lived.
	sleep 30 &
	local daemon=$!
	echo "$daemon" > "$T/run/x7-app.pid"
	rm -f "$T/ra.log"
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "RF-2 a recycled pid (the file names a process that is no app): the benchmark runs" \
		eval '[ $ST = 0 ] && [ -e "$T/ra.log" ]'
	kill "$daemon" 2> /dev/null
	wait "$daemon" 2> /dev/null
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "RF-2 a stale x7-app.pid is not a reason" eval '[ $ST = 0 ]'

	new_env refuse3
	sleep 30 &
	local other=$!
	mkdir "$T/run/x7-bench.lock"
	echo "$other" > "$T/run/x7-bench.lock/pid"
	bench --core core.so --content rom.bin --frames 100
	check "RF-3 another x7-bench running: exit 3" \
		eval '[ $ST = 3 ] && pj "$T/out" "\"another x7-bench\" in L[0][\"error\"]"'
	check "RF-3 ...and its lock is left alone" eval '[ "$(cat "$T/run/x7-bench.lock/pid")" = "$other" ]'
	kill "$other" 2> /dev/null
	wait "$other" 2> /dev/null
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "RF-3 a stale lock (its owner is gone) is taken over" eval '[ $ST = 0 ]'
	check "RF-3 ...and removed at the end" eval '[ ! -e "$T/run/x7-bench.lock" ]'
}

fstate() {	# the state letter of a process
	sed 's/^.*) //' "/proc/$1/stat" 2> /dev/null | cut -c1
}

t_frontend() {
	new_env fe
	"$FAKE_FE" &
	local fe=$!
	echo "$fe" > "$T/frontend.pid"
	sleep 0.2
	bench --core core.so --content rom.bin --frames 100 --repeat 2
	check "FE-1 the frontend is stopped while RetroArch runs..." eval 'grep -c "frontend=T" "$T/ra.log" | grep -qx 2'
	check "FE-1 ...and running again afterwards" eval '[ "$(fstate "$fe")" != T ]'
	bench --core core.so --content rom.bin --frames 100 --repeat 1 --no-pause-frontend
	check "FE-2 --no-pause-frontend leaves it alone" eval '[ "$(tail -n 1 "$T/ra.log" | sed "s/.*frontend=//")" = S ]'

	# look-alikes are never stopped: a process named x7-frontend that the pid
	# file does not name, and a pid file that names another program
	kill "$fe" 2> /dev/null
	wait "$fe" 2> /dev/null
	new_env fe2
	cp "$FAKE_RA" "$WORK/fake/other-prog"
	"$WORK/fake/other-prog" &
	local other=$!
	"$FAKE_FE" &
	local named=$!
	sleep 0.2
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "FE-4 no pid file: nothing is stopped (not even a process of the frontend's name)" \
		eval '[ "$(fstate "$named")" = S ] && grep -q "frontend=-" "$T/ra.log"'
	echo "$other" > "$T/frontend.pid"
	echo 2 > "$T/ra.sleep"
	: > "$T/ra.log"
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "FE-4 a pid file naming a process of another program (exe differs): not stopped" \
		eval '[ "$(fstate "$other")" = S ] && grep -q "frontend=S" "$T/ra.log"'
	echo 99999999 > "$T/frontend.pid"
	bench --core core.so --content rom.bin --frames 100 --repeat 1
	check "FE-4 a stale pid file: nothing stopped, the run goes on (exit 0)" eval '[ $ST = 0 ]'
	kill "$other" "$named" 2> /dev/null
	wait "$other" "$named" 2> /dev/null

	# SIGKILL of x7-bench: the watchdog still lets the frontend go on
	new_env fe3
	"$FAKE_FE" &
	fe=$!
	echo "$fe" > "$T/frontend.pid"
	sleep 0.2
	echo 4 > "$T/ra.sleep"
	benv
	"${BENV[@]}" $SHC "$BENCH" --core core.so --content rom.bin --frames 100 --repeat 1 \
		> /dev/null 2>&1 &
	local b=$! i
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
		[ "$(fstate "$fe")" = T ] && break
		sleep 0.2
	done
	check "FE-3 (setup) the frontend is stopped during the run" eval '[ "$(fstate "$fe")" = T ]'
	kill -9 "$b" 2> /dev/null
	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
		[ "$(fstate "$fe")" != T ] && break
		sleep 0.2
	done
	check "FE-3 x7-bench killed with SIGKILL: the watchdog continues the frontend within 3 s" \
		eval '[ "$(fstate "$fe")" != T ]'
	wait "$b" 2> /dev/null
	kill "$fe" 2> /dev/null
	wait "$fe" 2> /dev/null
	pkill -f "$T/ra" 2> /dev/null
	sleep 0.2
}

t_misc() {
	new_env misc
	bench --info
	check "MS-1 --info: JSON with the folder, storage and the system block" \
		pj "$T/out" 'L[0]["info"] is True and L[0]["storage"] == "X7DATA" and "nzclk_mhz" in L[0]["system"] and L[0]["running"] is None'
	bench --list
	check "MS-1 --list: names and sizes" \
		pj "$T/out" 'sorted(f["name"] for f in L[0]["files"]) == ["core.so","rom.bin","rom.state"] and all(f["bytes"] > 0 for f in L[0]["files"]) and "free_kb" in L[0]'
	bench --rm rom.state
	check "MS-2 --rm removes one file" eval '[ $ST = 0 ] && [ ! -e "$T/bench/rom.state" ] && [ -e "$T/bench/rom.bin" ]'
	bench --rm ../run
	check "MS-2 --rm refuses a path: exit 2" eval '[ $ST = 2 ]'
	bench --rm nothere
	check "MS-2 --rm of a missing file: exit 1" eval '[ $ST = 1 ]'
	bench
	check "MS-3 no arguments: usage, exit 2" eval '[ $ST = 2 ]'
	bench --info extra
	check "MS-3 (an extra word after --info is ignored, still a clean exit)" eval '[ $ST = 0 ]'
}

# the loopback transfers need BusyBox's nc with -s
t_transfer() {
	new_env xf
	head -c 300000 /dev/urandom > "$T/data"
	local sum size i p
	sum=$(sha256sum "$T/data" | cut -d' ' -f1)
	size=$(wc -c < "$T/data" | tr -d ' ')

	p=$((PORT + 1))
	: > "$T/out"
	bench --receive core.so --port "$p" --size "$size" --sha256 "$sum" --timeout 20 &
	local r=$!
	for i in $(seq 50); do grep -q X7B-LISTENING "$T/out" 2> /dev/null && break; sleep 0.1; done
	check "XF-1 --receive prints X7B-LISTENING once the port is open" grep -qx X7B-LISTENING "$T/out"
	"$NC" 127.0.0.1 "$p" < "$T/data" > /dev/null 2>&1
	wait "$r"
	check "XF-1 the file arrives, byte for byte, under its name" cmp -s "$T/data" "$T/bench/core.so"
	check "XF-1 the JSON: name, bytes, sha256, seconds" \
		pj <(grep -v X7B-LISTENING "$T/out") 'L[0]["received"] == "core.so" and L[0]["bytes"] == '"$size"' and L[0]["sha256"] == "'"$sum"'" and "seconds" in L[0]'
	check "XF-1 no partial file is left" eval '[ -z "$(ls -A "$T/bench" | grep "^\.recv")" ]'

	p=$((PORT + 2))
	: > "$T/out"
	bench --receive bad.so --port "$p" --sha256 "$(printf '0%.0s' $(seq 64))" --timeout 20 &
	r=$!
	for i in $(seq 50); do grep -q X7B-LISTENING "$T/out" 2> /dev/null && break; sleep 0.1; done
	"$NC" 127.0.0.1 "$p" < "$T/data" > /dev/null 2>&1
	wait "$r"
	check "XF-2 a wrong sha256: error, exit 1, the file is not kept" \
		eval '[ ! -e "$T/bench/bad.so" ] && grep -q "sha256 mismatch" "$T/out"'

	p=$((PORT + 3))
	: > "$T/out"
	bench --receive short.so --port "$p" --size 10 --timeout 20 &
	r=$!
	for i in $(seq 50); do grep -q X7B-LISTENING "$T/out" 2> /dev/null && break; sleep 0.1; done
	"$NC" 127.0.0.1 "$p" < "$T/data" > /dev/null 2>&1
	wait "$r"
	check "XF-3 more than --size: refused, nothing stored" \
		eval '[ ! -e "$T/bench/short.so" ] && grep -q "more than 10 bytes" "$T/out"'

	p=$((PORT + 4))
	bench --receive none.so --port "$p" --size 10 --timeout 1
	check "XF-4 nobody connects: error after the timeout, exit 1" \
		eval '[ $ST = 1 ] && grep -q "nothing arrived within 1 s" "$T/out" && [ ! -e "$T/bench/none.so" ]'

	for n in ../x .hid a/b -x '' "$(printf 'a%.0s' $(seq 70))"; do
		bench --receive "$n"
		[ $ST = 2 ] || { bad "XF-5 name \"$n\" must be refused with 2"; continue; }
	done
	ok "XF-5 bad names (../x, .hid, a/b, -x, empty, 70 characters): exit 2"
	check "XF-5 ...and nothing was created" eval '[ "$(ls "$T/bench" | tr "\n" " ")" = "core.so rom.bin rom.state " ]'

	# neither --size nor --sha256: a transfer cut off half way would be
	# stored as a whole file (head sees the end of the stream wherever it
	# comes, so the pipeline's status is 0), so it is a usage error
	p=$((PORT + 15))
	bench --receive nosize.bin --port "$p" --timeout 1
	check "XF-8 --receive with neither --size nor --sha256: usage error (2), nothing listened or stored" \
		eval '[ $ST = 2 ] && pj "$T/out" "\"--size or --sha256\" in L[0][\"error\"]" &&
		! grep -q X7B-LISTENING "$T/out" && [ ! -e "$T/bench/nosize.bin" ]'

	p=$((PORT + 5))
	cp "$T/data" "$T/bench/out.bin"
	: > "$T/out"
	bench --send out.bin --port "$p" --timeout 20 &
	r=$!
	for i in $(seq 50); do grep -q X7B-LISTENING "$T/out" 2> /dev/null && break; sleep 0.1; done
	"$NC" 127.0.0.1 "$p" < /dev/null > "$T/got" 2> /dev/null
	wait "$r"
	check "XF-6 --send serves the file to the first connection" cmp -s "$T/data" "$T/got"
	check "XF-6 ...and reports it" pj <(grep -v X7B-LISTENING "$T/out") 'L[0]["sent"] == "out.bin" and L[0]["bytes"] == '"$size"
	bench --send nothere.bin
	check "XF-6 --send of a missing file: exit 1" eval '[ $ST = 1 ]'

	# the listener binds the given address only
	p=$((PORT + 6))
	: > "$T/out"
	bench --receive x.bin --port "$p" --size 10 --timeout 3 &
	r=$!
	for i in $(seq 50); do grep -q X7B-LISTENING "$T/out" 2> /dev/null && break; sleep 0.1; done
	check "XF-7 the listener is on 127.0.0.1 (the bind address), not on every interface" \
		eval '"$NETSTAT" -ltn | awk -v p=":$p" "\$4 ~ p { print \$4 }" | grep -qx "127.0.0.1:$p"'
	wait "$r"
}

alive() { kill -0 "$1" 2> /dev/null && [ "$(fstate "$1")" != Z ]; }

# Ctrl-C and friends, SIGKILL, races
t_signals() {
	local st pid i p n

	# a run: SIGINT / SIGTERM end RetroArch's whole group, the scratch folder and the lock go
	for sig in INT TERM; do
		new_env sig$sig
		echo "37.$$" > "$T/ra.sleep"
		st=$(sigrun $sig "x7-bench: " --core core.so --content rom.bin --frames 100 --repeat 1)
		pid=$(cat "$T/ra.pid" 2> /dev/null)
		sleep 0.3
		check "SG-1 SIG$sig during a run: x7-bench ends (130)" eval '[ "$st" = 130 ]'
		check "SG-1 ...RetroArch and its sleep are gone, not left to run on" \
			eval '[ -n "$pid" ] && ! alive "$pid" && ! pgrep -fx "sleep 37.$$" > /dev/null'
		check "SG-1 ...no scratch folder, no lock" eval '[ -z "$(ls "$T/tmp")" ] && [ ! -e "$T/run/x7-bench.lock" ]'
		pkill -fx "sleep 37.$$" 2> /dev/null
	done

	# SIGKILL of x7-bench: the watchdog ends RetroArch's group, cleans up and frees the lock
	new_env kill
	echo 30 > "$T/ra.sleep"
	benv
	"${BENV[@]}" $SHC "$BENCH" --core core.so --content rom.bin --frames 100 --repeat 1 --no-pause-frontend > /dev/null 2>&1 &
	local b=$!
	for i in $(seq 40); do [ -s "$T/ra.pid" ] && break; sleep 0.1; done
	pid=$(cat "$T/ra.pid" 2> /dev/null)
	check "SG-2 (setup) RetroArch is running" eval '[ -n "$pid" ] && alive "$pid"'
	kill -9 "$b" 2> /dev/null
	for i in $(seq 40); do alive "$pid" || break; sleep 0.1; done
	check "SG-2 x7-bench killed with SIGKILL: the watchdog ends RetroArch within 4 s" eval '! alive "$pid"'
	for i in $(seq 40); do [ -z "$(ls "$T/tmp")" ] && [ ! -e "$T/run/x7-bench.lock" ] && break; sleep 0.1; done
	check "SG-2 ...and removes the scratch folder and the lock" \
		eval '[ -z "$(ls "$T/tmp")" ] && [ ! -e "$T/run/x7-bench.lock" ]'
	wait "$b" 2> /dev/null
	pkill -f "$T/ra" 2> /dev/null

	# the game check is after the frontend stop: a refusal leaves the frontend running
	new_env gamefe
	"$FAKE_FE" &
	local fe=$!
	echo "$fe" > "$T/frontend.pid"
	"$FAKE_RA" &
	local ra=$!
	sleep 0.2
	bench --core core.so --content rom.bin --frames 100
	check "SG-3 a game running: refused (3) ..." eval '[ $ST = 3 ]'
	check "SG-3 ...and the frontend is not left stopped" eval '[ "$(fstate "$fe")" != T ]'
	kill "$ra" "$fe" 2> /dev/null
	wait "$ra" "$fe" 2> /dev/null

	# two benches racing for a stale lock: exactly one wins
	new_env race
	sleep 0 &
	p=$!
	wait "$p"
	mkdir "$T/run/x7-bench.lock"
	echo "$p" > "$T/run/x7-bench.lock/pid"
	echo 1 > "$T/ra.sleep"
	benv
	local r1 r2
	"${BENV[@]}" $SHC "$BENCH" --core core.so --content rom.bin --frames 100 --repeat 1 --no-pause-frontend > "$T/o1" 2>&1 &
	r1=$!
	"${BENV[@]}" $SHC "$BENCH" --core core.so --content rom.bin --frames 100 --repeat 1 --no-pause-frontend > "$T/o2" 2>&1 &
	r2=$!
	wait "$r1"
	n=$?
	wait "$r2"
	n="$n $?"
	case "$n" in "0 3"|"3 0") ok "SG-4 a stale lock taken by two at once: one ran (0), one refused (3)" ;; *) bad "SG-4 two benches racing for a stale lock: statuses $n" ;; esac
	check "SG-4 ...and RetroArch ran once" eval '[ "$(grep -c "^run " "$T/ra.log")" = 1 ]'
}

# transfers: Ctrl-C, a port that is taken, partial files
t_xfer_signals() {
	local st p i q listening
	listening() { "$NETSTAT" -ltn | awk -v p=":$1" '$4 ~ (p "$") { f = 1 } END { exit !f }'; }

	for sig in INT TERM; do
		new_env xs$sig
		p=$((PORT + 10))
		[ $sig = TERM ] && p=$((PORT + 11))
		st=$(sigrun $sig X7B-LISTENING --receive got.bin --port "$p" --size 5000 --timeout 60)
		sleep 0.3
		check "XS-1 SIG$sig during --receive: x7-bench ends (130)" eval '[ "$st" = 130 ]'
		check "XS-1 ...nc is gone: nothing listens on the port" eval '! listening "$p"'
		check "XS-1 ...no partial file left" eval '[ -z "$(ls -A "$T/bench" | grep "^\.recv")" ]'
		# the same port again works, and is answered by the new listener
		head -c 5000 /dev/urandom > "$T/data"
		# the out file still holds the line of the run just killed, and
		# the new bench may not have truncated it yet: empty it first,
		# and wait for the port itself, or nc can connect before anyone
		# listens (a CI flake: no file)
		: > "$T/out"
		bench --receive again.bin --port "$p" --size 5000 --timeout 20 &
		q=$!
		for i in $(seq 100); do
			grep -q X7B-LISTENING "$T/out" 2> /dev/null &&
				listening "$p" && break
			sleep 0.1
		done
		"$NC" 127.0.0.1 "$p" < "$T/data" > /dev/null 2>&1
		wait "$q"
		check "XS-1 ...a retry on the same port gets its file" cmp -s "$T/data" "$T/bench/again.bin"
	done

	new_env xssend
	head -c 4000 /dev/urandom > "$T/bench/s.bin"
	p=$((PORT + 12))
	st=$(sigrun INT X7B-LISTENING --send s.bin --port "$p" --timeout 60)
	sleep 0.3
	check "XS-2 SIGINT during --send: ends (130), nothing listens any more" eval '[ "$st" = 130 ] && ! listening "$p"'

	# a port that something else listens on: refused, not "listening"
	new_env xsbusy
	p=$((PORT + 13))
	"$NC" -l -s 127.0.0.1 -p "$p" < /dev/null > /dev/null 2>&1 &
	q=$!
	for i in $(seq 30); do listening "$p" && break; sleep 0.1; done
	bench --receive x.bin --port "$p" --size 10 --timeout 5
	check "XS-3 the port is taken: exit 1, no X7B-LISTENING for the old listener" \
		eval '[ $ST = 1 ] && ! grep -q X7B-LISTENING "$T/out" && grep -q "already in use" "$T/out"'
	kill "$q" 2> /dev/null
	wait "$q" 2> /dev/null

	# stale and live partial files
	new_env xspart
	sh -c 'echo $$' > "$T/deadpid"
	echo x > "$T/bench/.recv.$(cat "$T/deadpid")"
	echo y > "$T/bench/.recv.$$"
	bench --list
	check "XS-4 --list removes the partial of a dead owner and shows the live one" \
		eval '[ ! -e "$T/bench/.recv.$(cat "$T/deadpid")" ] && pj "$T/out" "[f[\"name\"] for f in L[0][\"partials\"]] == [\".recv.$$\"] and [f[\"name\"] for f in L[0][\"files\"]] == [\"core.so\",\"rom.bin\",\"rom.state\"]"'
	echo x > "$T/bench/.recv.$(cat "$T/deadpid")"
	p=$((PORT + 14))
	bench --receive nothing.bin --port "$p" --size 10 --timeout 1
	check "XS-4 --receive clears stale partials too, and not the live one" \
		eval '[ ! -e "$T/bench/.recv.$(cat "$T/deadpid")" ] && [ -e "$T/bench/.recv.$$" ]'
}

t_real() {
	[ -n "${X7_TEST_RETROARCH:-}" ] || { skip "RA (set X7_TEST_RETROARCH to a host build of the patched RetroArch)"; return; }
	new_env real
	local inc
	inc=$(dirname "$X7_TEST_RETROARCH")/libretro-common/include
	gcc -shared -fPIC -O2 -I"$inc" -o "$T/bench/stub_libretro.so" "$HERE/stubcore.c" || { bad "RA stubcore build"; return; }
	echo rom > "$T/bench/rom.bin"
	printf '\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0' > "$T/bench/rom.state"
	X7_BENCH_RA=$X7_TEST_RETROARCH
	env -i PATH="$T/bin" HOME="$T" X7_BENCH_DIR="$T/bench" X7_BENCH_RA="$X7_TEST_RETROARCH" X7_BENCH_PERFSTAT=/none \
		X7_BENCH_RUN="$T/run" X7_BENCH_SYS="$T/sys" X7_BENCH_TMP="$T/tmp" X7_BENCH_BIOS="$T" \
		$SHC "$BENCH" --core stub_libretro.so --content rom.bin --state rom.state --frames 200 --repeat 2 \
		--log "$T/ra.stderr" > "$T/out" 2> "$T/err"
	check "RA-1 the real RetroArch: two timed runs from its own timing line, unthrottled (over 100 fps)" \
		pj "$T/out" 'L[0]["timing"] == "runloop" and L[0]["fps"] > 100 and L[-1]["runs"] == 2 and L[0]["frames"] >= 197'
	check "RA-1 the saved state was loaded by the core" grep -q 'STUBCORE: state loaded' "$T/ra.stderr"
}

for SHN in ${X7BENCH_SHELLS:-$SHELLS}; do
	case $SHN in
	busybox)
		[ -n "${BBNC:-$BB}" ] || { echo "note: no busybox: the pass is skipped"; continue; }
		SHC="${BBNC:-$BB} sh" ;;
	*) SHC=$(command -v "$SHN") || continue ;;
	esac
	echo "== $SHN =="
	check "syntax ($SHN -n) x7-bench" $SHC -n "$BENCH"
	# (X7BENCH_ONLY=t_signals X7BENCH_SHELLS=busybox: just that, to work on it)
	if [ -n "${X7BENCH_ONLY:-}" ]; then
		"$X7BENCH_ONLY"
		continue
	fi
	t_bench
	t_refuse
	t_frontend
	t_misc
	t_transfer
	t_signals
	t_xfer_signals
	t_real
done
if [ -z "$BB" ]; then
	if [ -n "${X7_BUSYBOX_IGNORED:-}" ]; then
		echo "note: the BusyBox pass is skipped: $X7_BUSYBOX_IGNORED ignores the PATH"
	else
		echo "note: no busybox here (set X7_BUSYBOX): dash stood in for BusyBox ash"
	fi
fi

echo "== bench: $pass passed, $failn failed =="
exit $rc
