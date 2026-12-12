# SPDX-License-Identifier: GPL-3.0-or-later
"""x7stats - the statistics and the derived metrics of the performance
harness (standard library only; no serial port needed).

Used by bench.py (to summarise the repeats of a scene) and compare.py (to
decide whether two sets of repeats really differ).
"""
import math

# the counters x7-bench --counters reports (per run: totals for the whole
# process, start-up included; docs/PERF-HARNESS.md sections 5 and 6)
COUNTERS = ("cycles", "instructions", "branches", "branch_misses", "l1i_access",
            "l1i_miss", "l1d_access", "l1d_miss")
# older or shorter names for the same events
ALIASES = {"icache_misses": "l1i_miss", "dcache_misses": "l1d_miss"}

# metric -> (what it is, True when a higher value is better)
METRICS = {
    "fps": ("median frames per second", True),
    "instr": ("instructions per frame", False),
    "cycles": ("CPU cycles per frame", False),
    "ipc": ("instructions per cycle", True),
    "bmiss": ("branch misses per 1000 instructions", False),
    "imiss": ("instruction-cache misses per 1000 instructions", False),
    "dmiss": ("data-cache misses per 1000 instructions", False),
}


def median(xs):
    s = sorted(xs)
    n = len(s)
    if not n:
        return float("nan")
    if n % 2:
        return float(s[n // 2])
    return (s[n // 2 - 1] + s[n // 2]) / 2.0


def mean(xs):
    return sum(xs) / len(xs) if xs else float("nan")


def stddev(xs):
    """Sample standard deviation (n - 1); 0 for fewer than two values."""
    n = len(xs)
    if n < 2:
        return 0.0
    m = mean(xs)
    return math.sqrt(sum((x - m) ** 2 for x in xs) / (n - 1))


def describe(xs):
    return {
        "n": len(xs),
        "median": median(xs),
        "mean": mean(xs),
        "min": min(xs) if xs else float("nan"),
        "max": max(xs) if xs else float("nan"),
        "stddev": stddev(xs),
    }


# ------------------------------------------------------------ Mann-Whitney U

_exact_cache = {}


def _u_distribution(n, m):
    """Number of arrangements giving each U (no ties): dist[u]."""
    key = (n, m)
    if key in _exact_cache:
        return _exact_cache[key]
    # w[i][j][u] = w[i-1][j][u-j] + w[i][j-1][u]
    w = [[None] * (m + 1) for _ in range(n + 1)]
    for i in range(n + 1):
        for j in range(m + 1):
            if i == 0 or j == 0:
                w[i][j] = [1]
                continue
            size = i * j + 1
            cur = [0] * size
            up = w[i - 1][j]
            left = w[i][j - 1]
            for u in range(size):
                v = 0
                if 0 <= u - j < len(up):
                    v += up[u - j]
                if u < len(left):
                    v += left[u]
                cur[u] = v
            w[i][j] = cur
    _exact_cache[key] = w[n][m]
    return w[n][m]


def mann_whitney(a, b):
    """Two-sided Mann-Whitney U test of two samples.

    Returns (U of a, p). Exact when there are no ties and both samples have
    at most 20 values; otherwise the normal approximation with the tie and
    continuity corrections. p is 1.0 when the test has nothing to say (an
    empty sample, or all values equal).
    """
    n, m = len(a), len(b)
    if n == 0 or m == 0:
        return float("nan"), 1.0
    u = 0.0
    for x in a:
        for y in b:
            if x > y:
                u += 1.0
            elif x == y:
                u += 0.5
    pooled = sorted(list(a) + list(b))
    ties = 0
    i = 0
    tie_term = 0
    while i < len(pooled):
        j = i
        while j < len(pooled) and pooled[j] == pooled[i]:
            j += 1
        t = j - i
        if t > 1:
            ties += 1
            tie_term += t ** 3 - t
        i = j
    if not ties and n <= 20 and m <= 20:
        dist = _u_distribution(n, m)
        total = sum(dist)
        ui = int(round(u))
        lo = sum(dist[:ui + 1]) / total
        hi = sum(dist[ui:]) / total
        return u, min(1.0, 2.0 * min(lo, hi))
    nn = n + m
    sigma2 = n * m / 12.0 * ((nn + 1) - tie_term / (nn * (nn - 1.0)))
    if sigma2 <= 0:
        return u, 1.0
    z = (abs(u - n * m / 2.0) - 0.5) / math.sqrt(sigma2)
    if z < 0:
        z = 0.0
    return u, math.erfc(z / math.sqrt(2.0))


# ------------------------------------------------------------ derived values


def _counters(c):
    out = {}
    for k, v in (c or {}).items():
        if isinstance(v, (int, float)):
            out[ALIASES.get(k, k)] = v
    return out


def run_metrics(run, frames, baseline=None):
    """The metrics of one run record (a dict from x7-bench): fps always,
    the counter-based ones when the run has counters. `frames` is the
    scene's frame count, used when the run does not say.

    The counters of a run include the start-up (loading the core and the
    state), so with a `baseline` (x7-bench's short first run: {"frames": N,
    "counters": {...}}) its counters are subtracted and the difference is
    divided by the difference in frames, as the device does for its own
    summary; without one the totals are divided by the frames."""
    out = {}
    fps = run.get("fps")
    if fps is None and run.get("seconds"):
        fps = (run.get("frames") or frames) / float(run["seconds"])
    if fps is not None:
        out["fps"] = float(fps)
    c = _counters(run.get("counters"))
    f = run.get("frames") or frames
    if baseline and baseline.get("counters") and baseline.get("frames"):
        b = _counters(baseline["counters"])
        bf = float(baseline["frames"])
        if f and f > bf:
            c = {k: (v - b[k]) for k, v in c.items() if k in b}
            f = f - bf
    ins = c.get("instructions")
    cyc = c.get("cycles")
    if f and ins is not None:
        out["instr"] = ins / float(f)
    if f and cyc is not None:
        out["cycles"] = cyc / float(f)
    if ins and cyc:
        out["ipc"] = ins / float(cyc)
    if ins and ins > 0:
        for key, name in (("bmiss", "branch_misses"), ("imiss", "l1i_miss"),
                          ("dmiss", "l1d_miss")):
            if c.get(name) is not None:
                out[key] = 1000.0 * c[name] / float(ins)
    return out


def device_facts(summary):
    """The CPU clock, charger and temperature of a run, from x7-bench's
    summary line (its "system" object: nzclk_mhz, battery{charging, charger},
    temp_c; null values are left out): {'clock': ..., 'charger': ...,
    'temp': ...}."""
    facts = {}
    sysd = (summary or {}).get("system") if isinstance(summary, dict) else None
    if not isinstance(sysd, dict):
        sysd = summary if isinstance(summary, dict) else {}
    bat = sysd.get("battery") if isinstance(sysd.get("battery"), dict) else {}
    for fact, val in (("clock", sysd.get("nzclk_mhz")),
                      ("charger", bat.get("charger")),
                      ("charging", bat.get("charging")),
                      ("temp", sysd.get("temp_c"))):
        if val is not None:
            facts[fact] = val
    return facts


def metric_samples(scene, metric):
    """The per-run values of a metric in a scene record of results.json."""
    vals = []
    for r in scene.get("runs", []):
        v = run_metrics(r, scene.get("frames"), scene.get("baseline"))
        if metric in v:
            vals.append(v[metric])
    return vals
