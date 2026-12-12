#!/usr/bin/env python3
"""DistortionBench helpers (standard library only).

  python scripts/bench.py ab OLD_BENCH NEW_BENCH [--rounds 5] [--seconds 5] [--quick | --scenario a,b]
      Runs the two builds interleaved (A, B, A, B, ...) on this machine and compares the
      median of each scenario across rounds. Interleaving spreads thermal drift and
      background load over both sides; comparing against yesterday's numbers does not.

  python scripts/bench.py table RESULTS.json [--markdown]
      Prints one run's results; --markdown for a CI job summary.

Build both benches in Release. Timings from shared CI runners swing 10-30%: use them
to see a platform's ballpark, never as a gate (scripts/bench_instructions.py is the gate).
"""
import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile


def run_bench(binary, seconds, selection, out_path):
    cmd = [binary, "--seconds", str(seconds), "--json", out_path] + selection
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    with open(out_path, encoding="utf-8") as f:
        return json.load(f)


def selection_args(args):
    if args.scenario:
        return ["--scenario", args.scenario]
    if args.quick:
        return ["--quick"]
    return []


def cmd_ab(args):
    sel = selection_args(args)
    runs = {"A": [], "B": []}
    with tempfile.TemporaryDirectory() as tmp:
        for r in range(args.rounds):
            for side, binary in (("A", args.a), ("B", args.b)) if r % 2 == 0 else (("B", args.b), ("A", args.a)):
                out = os.path.join(tmp, f"{side}{r}.json")
                runs[side].append(run_bench(os.path.abspath(binary), args.seconds, sel, out))
                print(f"round {r + 1}/{args.rounds}: {side} done", file=sys.stderr)

    def medians(side, key):
        per = {}
        for run in runs[side]:
            for s in run["scenarios"]:
                per.setdefault(s["name"], []).append(s[key])
        return {k: statistics.median(v) for k, v in per.items()}

    a_core, b_core = medians("A", "realtime_pct"), medians("B", "realtime_pct")
    a_p99, b_p99 = medians("A", "p99_us"), medians("B", "p99_us")
    info = runs["A"][0]
    print(f"\n{info['cpu']} | {info['os']} | {info['arch']} | A: {info['compiler']}  B: {runs['B'][0]['compiler']}")
    print(f"median of {args.rounds} interleaved rounds, {args.seconds} s each\n")
    print(f"{'scenario':26s} {'A core%':>8s} {'B core%':>8s} {'change':>8s}   {'A p99us':>8s} {'B p99us':>8s} {'change':>8s}")
    for name in a_core:
        if name not in b_core:
            continue
        dc = (b_core[name] / a_core[name] - 1.0) * 100.0 if a_core[name] else 0.0
        dp = (b_p99[name] / a_p99[name] - 1.0) * 100.0 if a_p99[name] else 0.0
        print(f"{name:26s} {a_core[name]:7.2f}% {b_core[name]:7.2f}% {dc:+7.1f}%   "
              f"{a_p99[name]:8.1f} {b_p99[name]:8.1f} {dp:+7.1f}%")
    return 0


def cmd_table(args):
    with open(args.results, encoding="utf-8") as f:
        run = json.load(f)
    head = f"{run['cpu']} | {run['os']} | {run['arch']} | {run['compiler']} | {run['build']} | {run['version']}"
    rows = [(s["name"], s["rate"], s["block"], s["channels"], s["oversampling"], s["p50_us"], s["p99_us"],
             s["max_us"], s["deadline_us"], s["realtime_pct"], s["p99_deadline_pct"]) for s in run["scenarios"]]
    if args.markdown:
        print(f"### DistortionBench\n\n{head}\n")
        print("Shared CI runner: indicative only, never a gate.\n")
        print("| scenario | rate | block | ch | os | p50 µs | p99 µs | max µs | deadline µs | core % | p99 / deadline |")
        print("|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|")
        for r in rows:
            print(f"| {r[0]} | {r[1]:.0f} | {r[2]} | {r[3]} | {r[4]} | {r[5]:.1f} | {r[6]:.1f} | {r[7]:.1f} | "
                  f"{r[8]:.1f} | {r[9]:.2f}% | {r[10]:.1f}% |")
    else:
        print(head)
        for r in rows:
            print(f"{r[0]:26s} p50 {r[5]:7.1f} us  p99 {r[6]:7.1f} us  max {r[7]:7.1f} us  "
                  f"core {r[9]:5.2f}%  p99/deadline {r[10]:5.1f}%")
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)

    ab = sub.add_parser("ab", help="interleaved A/B of two bench builds")
    ab.add_argument("a")
    ab.add_argument("b")
    ab.add_argument("--rounds", type=int, default=5)
    ab.add_argument("--seconds", type=float, default=5)
    ab.add_argument("--quick", action="store_true")
    ab.add_argument("--scenario")
    ab.set_defaults(func=cmd_ab)

    tb = sub.add_parser("table", help="print one results file")
    tb.add_argument("results")
    tb.add_argument("--markdown", action="store_true")
    tb.set_defaults(func=cmd_table)

    args = p.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
