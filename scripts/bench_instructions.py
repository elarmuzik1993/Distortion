#!/usr/bin/env python3
"""CI performance gate: instructions executed per scenario, under valgrind's callgrind.

  python scripts/bench_instructions.py --bench build/.../DistortionBench \
      --baseline bench/instructions-baseline.json [--write-baseline new.json]

For each scenario DistortionBench tags [gate], runs
  valgrind --tool=callgrind --toggle-collect=sledge_bench_measured_region \
      DistortionBench --instructions --scenario <name> --seconds 1
which counts only the instructions of processing (not startup, prepare or the input
generator). Every scenario is seeded, so the count barely moves between runs, unlike
timings on a shared runner. Each scenario runs twice to prove that.

Exit 1 when a scenario costs more than THRESHOLD over the baseline. A scenario more than
THRESHOLD cheaper passes with a notice to update the baseline. No baseline, or one made
by a different compiler / build type / arch (a runner image update): report only, exit 0,
so a toolchain bump never fails a build; refresh the baseline from the run's output.

Linux only (valgrind). Standard library only.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

THRESHOLD = 0.03      # 3 %
REPEAT_TOLERANCE = 0.001


def bench_info(bench):
    out = subprocess.run([bench, "--info"], check=True, capture_output=True, text=True).stdout
    return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)


def gate_scenarios(bench):
    out = subprocess.run([bench, "--list"], check=True, capture_output=True, text=True).stdout
    return [line.split()[0] for line in out.splitlines() if "[gate]" in line]


def count(bench, scenario, seconds, tmp):
    out_file = os.path.join(tmp, "callgrind.out")
    subprocess.run(["valgrind", "--tool=callgrind", "--toggle-collect=sledge_bench_measured_region",
                    f"--callgrind-out-file={out_file}", bench, "--instructions", "--scenario", scenario,
                    "--seconds", str(seconds)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(out_file, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"^(?:summary|totals):\s+(\d+)", line)
            if m:
                return int(m.group(1))
    raise RuntimeError(f"no instruction total in callgrind output for {scenario}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bench", required=True)
    p.add_argument("--baseline", required=True)
    p.add_argument("--write-baseline", help="write this run as a baseline file")
    p.add_argument("--seconds", type=float, default=1.0)
    args = p.parse_args()

    bench = os.path.abspath(args.bench)
    info = bench_info(bench)
    identity = {k: info.get(k, "") for k in ("compiler", "build", "arch")}

    baseline = None
    if os.path.exists(args.baseline):
        with open(args.baseline, encoding="utf-8") as f:
            baseline = json.load(f)

    comparable = (baseline is not None
                  and all(baseline.get(k) == v for k, v in identity.items())
                  and baseline.get("seconds") == args.seconds)

    results, unstable = {}, []
    with tempfile.TemporaryDirectory() as tmp:
        for name in gate_scenarios(bench):
            first = count(bench, name, args.seconds, tmp)
            second = count(bench, name, args.seconds, tmp)
            if abs(second - first) > REPEAT_TOLERANCE * first:
                unstable.append(f"{name}: {first} vs {second}")
            results[name] = min(first, second)
            print(f"{name}: {results[name]:,} instructions", flush=True)

    rows, failed, faster = [], [], []
    for name, n in results.items():
        base = (baseline or {}).get("scenarios", {}).get(name) if comparable else None
        if base:
            change = n / base - 1.0
            verdict = "ok"
            if change > THRESHOLD:
                verdict = "SLOWER"
                failed.append(name)
            elif change < -THRESHOLD:
                verdict = "faster"
                faster.append(name)
            rows.append(f"| {name} | {base:,} | {n:,} | {change * 100:+.2f}% | {verdict} |")
        else:
            rows.append(f"| {name} | | {n:,} | | new |")

    lines = ["### Instruction-count gate (callgrind)", "",
             f"`{identity['compiler']}` | {identity['build']} | {identity['arch']} | "
             f"{args.seconds:g} s of audio per scenario | fails above +{THRESHOLD * 100:.0f}%", ""]
    if baseline is None:
        lines += ["**No baseline yet: report only.** Commit this run's baseline "
                  "(the `bench-instructions` artifact) as `bench/instructions-baseline.json`.", ""]
    elif not comparable:
        lines += ["**Baseline is from a different compiler, build, arch or length: report only.** "
                  f"Baseline: `{baseline.get('compiler')}` {baseline.get('build')} {baseline.get('arch')}. "
                  "Refresh it from this run's `bench-instructions` artifact.", ""]
    lines += ["| scenario | baseline | this run | change | |", "|---|---:|---:|---:|---|"] + rows
    if unstable:
        lines += ["", "**Counts were not repeatable** (two runs differ by more than 0.1%): "
                  + "; ".join(unstable)]
    if faster and not failed:
        lines += ["", f"Cheaper than the baseline: {', '.join(faster)}. Update the baseline so the gate "
                      "protects the gain."]
    report = "\n".join(lines)
    print("\n" + report)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(report + "\n")

    if args.write_baseline:
        with open(args.write_baseline, "w", encoding="utf-8") as f:
            json.dump({**identity, "seconds": args.seconds, "scenarios": results}, f, indent=2, sort_keys=True)
            f.write("\n")

    if comparable and failed:
        print(f"\nFAIL: more than {THRESHOLD * 100:.0f}% more instructions: {', '.join(failed)}", file=sys.stderr)
        return 1
    if unstable:
        print("\nFAIL: instruction counts are not repeatable, so the gate cannot be trusted", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
