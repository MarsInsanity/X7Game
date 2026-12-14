#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""bench_loop - REMOTE-PLAN.md 6's loop, as a runnable example: launch a
game, wait for it to settle, then for each core (or option set) push it,
re-enter the game and run x7-bench over the serial shell; the stream stays
off the whole time, and x7-bench's own pause keeps even the daemon's idle
hashing out of the timed runs.

  python bench_loop.py --port COM5 --system gba --rom sport.gba \
      core_a.so core_b.so

The `wait_change` after a run is the cheap signal that the game is still
alive; `frame_stats` is the live picture between runs. A real timing
number still comes from x7-bench itself (docs/PERF-HARNESS.md 5). A launch
made here is not counted toward the play allowance (SECURITY.md 5.1): the
daemon starts it, not the frontend."""
import argparse
import json
import os
import sys

import x7perf
import x7remote


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    x7perf.add_connection_args(ap)
    x7remote.add_remote_args(ap)
    ap.add_argument("cores", nargs="+", help="core .so files (or option sets) to try")
    ap.add_argument("--system", default="gba")
    ap.add_argument("--rom", required=True)
    ap.add_argument("--frames", type=int, default=1800)
    ap.add_argument("--repeat", type=int, default=3)
    args = ap.parse_args(argv)

    r = x7remote.Remote(port=args.port, baud=args.baud, host=args.host,
                        tcp_port=args.tcp_port, relay=args.relay,
                        pc_host=args.pc_host, net=args.net,
                        bridge_token=args.bridge_token,
                        bridge_token_file=args.bridge_token_file,
                        verbose=args.verbose)
    try:
        r.launch(args.system, args.rom)
        if not r.wait_stable(1500, timeout=30):
            sys.stderr.write("bench_loop: the screen never settled; the last of "
                             "the log:\n%s\n" % r.log_tail(20))
        results = []
        for variant in args.cores:
            r.push(variant)			# sha256 checked, cached if identical
            r.press("start")			# re-enter (or restart) the game
            if not r.wait_stable(1500, timeout=30):
                sys.stderr.write("bench_loop: %s did not settle\n" % variant)
            res = r.console().bench(variant, args.rom, frames=args.frames,
                                    repeat=args.repeat)
            results.append(res.to_dict())
            print(json.dumps({"core": variant, "runs": res.to_dict()["runs"]}))
            if not r.wait_change(20):
                sys.stderr.write("bench_loop: the screen froze after %s; the last "
                                 "of the log:\n%s\n" % (variant, r.log_tail(50)))
        print(json.dumps({"frame_stats": r.frame_stats()}, sort_keys=True))
        return 0
    finally:
        r.close()


if __name__ == "__main__":
    sys.exit(main())
