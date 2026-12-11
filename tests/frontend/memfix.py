"""memfix - the fake /proc of memory.sh (Settings > Memory): an idle
console of 117 MB, the frontend at ~25 MB, x7-hwmon at ~1 MB, BusyBox's
init, syslogd, klogd, a shell and getty, 45 kernel threads (two without
the Kthread line, as older kernels write them), one zombie.

    memfix.py <root> [--rss]

writes <root>/proc/meminfo and <root>/proc/<pid>/{status,smaps_rollup};
--rss leaves smaps_rollup out (a kernel without it). memcheck.py imports
the same numbers to work out what the page must show.
"""
import os
import sys

KB = 1024
MEMINFO = {
    'MemTotal': 114688, 'MemFree': 21504, 'MemAvailable': 79100,
    'Buffers': 1536, 'Cached': 61832, 'SwapCached': 0, 'Shmem': 2048,
    'Slab': 6656, 'SReclaimable': 2300, 'SUnreclaim': 4356,
    'KernelStack': 544, 'PageTables': 412, 'SwapTotal': 0, 'SwapFree': 0,
}
# pid, comm, Pss, Pss_File, VmRSS, RssFile (kB)
PROCS = [
    (1, 'init', 312, 210, 1060, 820),
    (118, 'syslogd', 176, 96, 820, 660),
    (120, 'klogd', 148, 88, 760, 640),
    (140, 'x7-hwmon', 1012, 260, 1700, 900),
    (141, 'x7-padd', 420, 130, 1100, 690),
    (155, 'sh', 268, 150, 1210, 980),
    (156, 'getty', 202, 120, 900, 770),
    (200, 'x7-frontend', 24480, 3100, 27300, 4600),
]
ZOMBIE = (230, 'x7-thumb', 200)		# pid, comm, parent
KTHREADS = [2] + list(range(3, 45))	# with "Kthread: 1"
KTHREADS_OLD = [45, 46]			# no Kthread line, PPid 2
GAME_HWM = 58600			# the fake game's VmHWM (kB): 60 MB


def put(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w') as f:
        f.write(text)


def user_status(pid, comm, rss, rss_file):
    return ('Name:\t%s\nUmask:\t0022\nState:\tS (sleeping)\nTgid:\t%d\n'
            'Pid:\t%d\nPPid:\t1\nVmPeak:\t%8d kB\nVmSize:\t%8d kB\n'
            'VmHWM:\t%8d kB\nVmRSS:\t%8d kB\nRssAnon:\t%8d kB\n'
            'RssFile:\t%8d kB\nRssShmem:\t%8d kB\nThreads:\t1\n'
            'Kthread:\t0\n' %
            (comm, pid, pid, rss * 3, rss * 3, rss, rss, rss - rss_file,
             rss_file, 0))


def rollup(pss, pss_file, rss):
    return ('00400000-7fff0000 ---p 00000000 00:00 0    [rollup]\n'
            'Rss:\t%8d kB\nPss:\t%8d kB\nPss_Dirty:\t%8d kB\n'
            'Pss_Anon:\t%8d kB\nPss_File:\t%8d kB\nPss_Shmem:\t%8d kB\n'
            'Shared_Clean:\t%8d kB\nPrivate_Dirty:\t%8d kB\n' %
            (rss, pss, pss - pss_file, pss - pss_file, pss_file, 0,
             rss - pss, pss - pss_file))


def main():
    root = sys.argv[1]
    rss_only = '--rss' in sys.argv[2:]
    proc = os.path.join(root, 'proc')
    put(os.path.join(proc, 'meminfo'),
        ''.join('%-15s %8d kB\n' % (k + ':', v) for k, v in MEMINFO.items()))
    for pid, comm, pss, pss_file, rss, rss_file in PROCS:
        d = os.path.join(proc, str(pid))
        put(os.path.join(d, 'status'), user_status(pid, comm, rss, rss_file))
        if not rss_only:
            put(os.path.join(d, 'smaps_rollup'), rollup(pss, pss_file, rss))
    pid, comm, parent = ZOMBIE
    put(os.path.join(proc, str(pid), 'status'),
        'Name:\t%s\nState:\tZ (zombie)\nPid:\t%d\nPPid:\t%d\nThreads:\t1\n'
        % (comm, pid, parent))
    for pid in KTHREADS:
        put(os.path.join(proc, str(pid), 'status'),
            'Name:\tkworker/%d\nState:\tI (idle)\nPid:\t%d\nPPid:\t%d\n'
            'Threads:\t1\nKthread:\t1\n' % (pid, pid, 0 if pid == 2 else 2))
    for pid in KTHREADS_OLD:
        put(os.path.join(proc, str(pid), 'status'),
            'Name:\tksoftirqd/%d\nState:\tS (sleeping)\nPid:\t%d\n'
            'PPid:\t2\nThreads:\t1\n' % (pid, pid))


if __name__ == '__main__':
    main()
