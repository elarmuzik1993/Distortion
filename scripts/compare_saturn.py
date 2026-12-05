# SPDX-License-Identifier: GPL-3.0-or-later
"""Sledge Distortion vs FabFilter Saturn 2, drive matched by THD at 1 kHz, on sines and DI.

For each pairing (Sledge clip type <-> Saturn style) and each Sledge drive:
  1. measure Sledge's THD on a 1 kHz sine at -12 dBFS;
  2. bisect Saturn's drive until its THD matches;
  3. measure both on 1 kHz sines at -24 / -12 / -6 dBFS (THD, gain, harmonics H2-H5) and
     the worst alias below 15 kHz from a 5 kHz tone;
  4. put each DI through both: loudness change, crest factor, short-term dynamics, and the
     long-term spectrum of each, loudness-matched, in seven bands.
Writes tones.csv, di.csv, summary.md and the loudness-matched renders (audio/, -18 LUFS).

With --freqs, steps 3-4 are replaced by low tones: THD and fundamental gain of each tone at
-12 / -6 dBFS, Sledge with Sub Guard off (a single full-range stage, like Saturn's one band)
and at its 60 Hz default. Writes lowend.csv and lowend.md.

With --sweep, THD by knob position on a 1 kHz sine at -24 / -18 / -12 / -6 dBFS: every Sledge
clip type (Sub Guard off) and every paired Saturn style. Writes knob_sweep.csv,
saturn2_knob.csv and sweep.md (Distortion Amount's build-up against Saturn's).

The analysis mirrors Source/Tools/Measure.h (tone on an odd FFT bin, rectangular window, so
every product lands on one bin and is named harmonic or alias). Results and method:
docs/MEASUREMENTS.md. Runs both plugins in-process through Spotify's pedalboard, so it needs
Saturn 2 installed and licensed on this machine, and a Release build of Sledge's VST3.

  pip install pedalboard numpy scipy soundfile pyloudnorm
  python scripts/compare_saturn.py --out build-rel/saturn_compare \\
      --di riff.wav --di take2.wav:30:30           # file[:start s[:length s]], 44.1 kHz
  python scripts/compare_saturn.py --out build-rel/saturn_compare --summary   # tables again
  python scripts/compare_saturn.py --out build-rel/saturn_lowend --freqs 40,50,60,80,100,125,160,200,250
  python scripts/compare_saturn.py --out build-rel/saturn_sweep --sweep
"""

import argparse
import csv
import sys
import time
from collections import defaultdict
from pathlib import Path

import numpy as np
import pedalboard
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

sys.path.insert(0, str(Path(__file__).parent))
import sledge_state  # noqa: E402

SR = 44100
N = 1 << 16
REPO = Path(__file__).resolve().parent.parent
SLEDGE = (REPO / "build-rel" / "Distortion_artefacts" / "Release" / "VST3" / "Sledge Distortion.vst3"
          / "Contents" / "x86_64-win" / "Sledge Distortion.vst3")
SATURN = Path(r"C:\Program Files\Common Files\VST3\FabFilter\FabFilter Saturn 2.vst3")
PAIRS = [
    ("Brutal Fuzz", "Heavy Saturation"),
    ("Tube Overdrive", "Warm Tube"),
    ("Tape Saturation", "Warm Tape"),
    ("Transformer Saturation", "Warm Transformer"),
    ("Diode Clipper", "Gentle Saturation"),
]
DRIVES = (20, 50, 80)
MATCH_DB = -12.0
LEVELS_DB = (-24.0, -12.0, -6.0)
LOW_LEVELS_DB = (-12.0, -6.0)
SUB_GUARD_MAX_HZ = 200.0  # subGuardFreq runs 0..200 Hz with skew 0.5
CLIPS = ["Brutal Fuzz", "Tube Overdrive", "Bit Crusher", "Tape Saturation", "Transformer Saturation",
         "Diode Clipper", "Decimator"]
SWEEP_KNOBS = (0, 0.5, 1, 2, 3, 5, 7.5, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100)
SWEEP_SHOW = (0.5, 5, 10, 20, 30, 50, 70, 100)
SWEEP_LEVELS_DB = (-24.0, -18.0, -12.0, -6.0)
BANDS = [(20, 100), (100, 300), (300, 1000), (1000, 3000), (3000, 6000), (6000, 12000), (12000, 20000)]
METER = pyln.Meter(SR)


def log(msg):
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-12))


def run(p, mono):
    x = np.stack([mono, mono]).astype(np.float32)
    return p.process(x, SR, buffer_size=512, reset=True)[0].astype(np.float64)


# ---------------------------------------------------------------- plugins

def set_sledge(p, clip, drive, sub_guard_hz=0.0):
    p.clip_type = clip
    for k, v in dict(distortion_amount=drive / 100.0, distortion_mix=1.0, global_mix=1.0, input_gain=0.5,
                     output_gain=0.5, waveshaper_mix=0.0, tone=1.0, shape=0.5,
                     # Sub Guard 0 Hz = off; it defaults to 60
                     sub_guard_frequency=(sub_guard_hz / SUB_GUARD_MAX_HZ) ** 0.5).items():
        p.parameters[k].raw_value = v
    for k, v in dict(auto_gain=True, compressor_enable=False, extreme=False, clean_boost=False,
                     clean_mode=False, lfo_enable=False, legacy_filter=False, mono_input=False,
                     bypass=False).items():
        setattr(p, k, v)
    assert p.clip_type == clip, p.clip_type
    assert abs(float(p.parameters["distortion_amount"].string_value) - drive) < 0.01
    assert p.parameters["shape"].string_value == "Flat"
    if sub_guard_hz:
        got = float(p.parameters["sub_guard_frequency"].string_value.split()[0])
        assert abs(got - sub_guard_hz) < 0.5, p.parameters["sub_guard_frequency"].string_value


def load_sledge(path):
    # With Settings > Recall Profile on, a new instance loads the last NAM profile when it is
    # first prepared, and pedalboard prepares on load. Restore a state without one, then
    # prove the clip type is what plays.
    p = pedalboard.load_plugin(str(path))
    p.raw_state = sledge_state.without_profile(p.raw_state)
    run(p, np.zeros(SR // 4))
    assert 'namProfilePath=""' in sledge_state.inner_xml(p.raw_state), "a NAM profile is still loaded"
    # At 100%: lower on the knob the gentle taper leaves both nearly clean.
    thd = []
    for clip in ("Brutal Fuzz", "Tube Overdrive"):
        set_sledge(p, clip, 100)
        thd.append(tone(p, 1000, -12.0)["thd"])
    assert abs(thd[0] - thd[1]) > 1.0, f"the clip type has no effect: {thd}"
    log(f"Sledge plays clip types (drive 100, -12 dBFS: Brutal Fuzz {thd[0]:.1f}%, Tube {thd[1]:.1f}% THD)")
    return p


def load_saturn(path):
    p = pedalboard.load_plugin(str(path))
    p.num_active_bands = 1.0
    p.high_quality_mode = "Good"
    for k, v in dict(input_gain=0.5, output_gain=0.5, mix=1.0, band_1_bass=0.5, band_1_mid=0.5,
                     band_1_treble=0.5, band_1_presence=0.5, band_1_level=0.5, band_1_drive_pan=0.5,
                     band_1_dynamics=0.5, band_1_feedback_amount=0.0, band_1_mix=1.0).items():
        p.parameters[k].raw_value = v
    assert p.parameters["output_gain"].string_value.startswith("0.00"), p.parameters["output_gain"].string_value
    assert p.parameters["band_1_dynamics"].string_value == "0.000", p.parameters["band_1_dynamics"].string_value
    return p


def set_saturn(p, style, drive01):
    p.band_1_style = style
    p.parameters["band_1_drive"].raw_value = float(drive01)
    assert p.band_1_style == style, p.band_1_style


# ---------------------------------------------------------------- tones

def tone(p, freq, level_db):
    k = int(round(freq * N / SR)) | 1
    f = k * SR / N
    x = 10 ** (level_db / 20) * np.sin(2 * np.pi * f * np.arange(SR + N + 4096) / SR)
    y = run(p, x)[SR:SR + N]
    pw = np.abs(np.fft.rfft(y)) ** 2
    fund = pw[k]
    harm, alias, used = {}, [], {0, k}
    for m in range(2, 16 * (N // k) + 1):
        b = (m * k) % N
        b = b if b <= N // 2 else N - b
        if b in used:
            continue
        used.add(b)
        if m * k < N // 2:
            harm[m] = pw[b]
        else:
            alias.append((b, pw[b]))
    audible = [a for b, a in alias if b * SR / N < 15000]
    return dict(thd=100 * np.sqrt(sum(harm.values()) / fund),
                harm={m: 10 * np.log10(harm.get(m, 1e-30) / fund) for m in range(2, 6)},
                worst_alias=10 * np.log10(max(audible) / fund) if audible else -200.0,
                gain=db(np.sqrt(np.mean(y ** 2))) - (level_db - 3.0103),
                fund_gain=db(2 * np.sqrt(fund) / N) - level_db)


def match_saturn(p, style, target):
    def thd(d):
        set_saturn(p, style, d)
        return tone(p, 1000, MATCH_DB)["thd"]
    if target <= thd(0.0):
        return 0.0
    if target >= thd(1.0):
        return 1.0
    lo, hi = 0.0, 1.0
    for _ in range(14):
        mid = 0.5 * (lo + hi)
        lo, hi = (mid, hi) if thd(mid) < target else (lo, mid)
    set_saturn(p, style, 0.5 * (lo + hi))
    return 0.5 * (lo + hi)


# ---------------------------------------------------------------- DI

def lufs(y):
    return METER.integrated_loudness(y)


def norm(y, target=-18.0):
    return y * 10 ** ((target - lufs(y)) / 20)


def dynamics(y):
    hop = int(0.05 * SR)
    r = db(np.sqrt(np.mean(y[: len(y) // hop * hop].reshape(-1, hop) ** 2, axis=1)))
    return float(np.std(r[r > r.max() - 40]))


def band_levels(y):
    f, pxx = signal.welch(y, SR, nperseg=8192)
    return [10 * np.log10(np.sum(pxx[(f >= a) & (f < b)]) + 1e-30) for a, b in BANDS]


def load_di(spec):
    parts = spec.split(":")
    # A Windows drive letter is part of the path, not a start time.
    if len(parts) > 1 and len(parts[0]) == 1:
        parts = [parts[0] + ":" + parts[1]] + parts[2:]
    path = Path(parts[0])
    x, sr = sf.read(path, dtype="float64", always_2d=True)
    if sr != SR:
        sys.exit(f"{path}: {sr} Hz, this script runs at {SR}")
    start = float(parts[1]) if len(parts) > 1 else 0.0
    end = start + float(parts[2]) if len(parts) > 2 else len(x) / SR
    return path.stem, x[int(start * SR): int(end * SR), 0]


def render_di(p, x):
    return run(p, np.concatenate([np.zeros(SR), x]))[SR:]  # 1 s of silence lets ramps settle


# ---------------------------------------------------------------- main

def measure(args):
    out = Path(args.out)
    (out / "audio").mkdir(parents=True, exist_ok=True)
    sledge, saturn = load_sledge(args.sledge), load_saturn(args.saturn)
    dis = dict(load_di(s) for s in args.di)
    for name, x in dis.items():
        sf.write(out / "audio" / f"{name}__input.wav", norm(x).astype(np.float32), SR, subtype="FLOAT")
        log(f"{name}: {len(x) / SR:.0f} s, {lufs(x):.1f} LUFS, dynamics {dynamics(x):.2f} dB")

    tone_rows, di_rows = [], []
    for clip, style in PAIRS:
        for drive in DRIVES:
            set_sledge(sledge, clip, drive)
            target = tone(sledge, 1000, MATCH_DB)["thd"]
            sat_drive = round(100 * match_saturn(saturn, style, target), 1)
            log(f"{clip} {drive}: THD {target:.1f}% -> {style} drive {sat_drive}%")
            base = dict(clip=clip, style=style, sledge_drive=drive, saturn_drive=sat_drive)
            for who, p in (("Sledge", sledge), ("Saturn", saturn)):
                for lvl in LEVELS_DB:
                    t, t5 = tone(p, 1000, lvl), tone(p, 5000, lvl)
                    tone_rows.append(dict(base, plugin=who, level_db=lvl, thd_pct=round(t["thd"], 2),
                                          gain_db=round(t["gain"], 2),
                                          **{f"h{m}_dbc": round(v, 1) for m, v in t["harm"].items()},
                                          alias5k_dbc=round(t5["worst_alias"], 1)))
                for name, x in dis.items():
                    y = render_di(p, x)
                    peak, rms = db(np.max(np.abs(y))), db(np.sqrt(np.mean(y ** 2)))
                    di_rows.append(dict(base, plugin=who, di=name, d_lufs=round(lufs(y) - lufs(x), 2),
                                        crest_db=round(float(peak - rms), 2), dyn_db=round(dynamics(y), 2),
                                        **{f"band_{a}_{b}": round(v, 2)
                                           for (a, b), v in zip(BANDS, band_levels(norm(y)))}))
                    tag = clip.split()[0].lower()
                    sf.write(out / "audio" / f"{name}__{tag}{drive}__{who.lower()}.wav",
                             norm(y).astype(np.float32), SR, subtype="FLOAT")
    for fname, rows in (("tones.csv", tone_rows), ("di.csv", di_rows)):
        with open(out / fname, "w", newline="") as fh:
            w = csv.DictWriter(fh, fieldnames=list(rows[0]))
            w.writeheader()
            w.writerows(rows)


def lowend(args):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    freqs = [float(f) for f in args.freqs.split(",")]
    sledge, saturn = load_sledge(args.sledge), load_saturn(args.saturn)
    rows = []
    for clip, style in PAIRS:
        for drive in DRIVES:
            set_sledge(sledge, clip, drive)
            target = tone(sledge, 1000, MATCH_DB)["thd"]
            sat_drive = round(100 * match_saturn(saturn, style, target), 1)
            log(f"{clip} {drive}: THD {target:.1f}% -> {style} drive {sat_drive}%")
            base = dict(clip=clip, style=style, sledge_drive=drive, saturn_drive=sat_drive)
            for who, p, sg in (("Sledge", sledge, 0.0), ("Sledge SG 60", sledge, 60.0), ("Saturn", saturn, None)):
                if sg is not None:
                    set_sledge(p, clip, drive, sg)
                for lvl in LOW_LEVELS_DB:
                    for f in freqs:
                        t = tone(p, f, lvl)
                        rows.append(dict(base, plugin=who, level_db=lvl, freq_hz=f, thd_pct=round(t["thd"], 2),
                                         fund_gain_db=round(t["fund_gain"], 2), gain_db=round(t["gain"], 2),
                                         **{f"h{m}_dbc": round(v, 1) for m, v in t["harm"].items()}))
    with open(out / "lowend.csv", "w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)


def lowend_summary(out):
    rows = list(csv.DictReader(open(out / "lowend.csv")))
    freqs = sorted({float(r["freq_hz"]) for r in rows})
    T = defaultdict(dict)
    for r in rows:
        T[(r["clip"], r["sledge_drive"], float(r["level_db"]))][(r["plugin"], float(r["freq_hz"]))] = r
    lines = []
    for lvl in LOW_LEVELS_DB:
        lines += [f"### THD (%) by tone at {lvl:.0f} dBFS (Sledge Sub Guard off / Saturn / Sledge Sub Guard 60)", "",
                  "| Sledge | Saturn 2 | " + " | ".join(f"{f:.0f} Hz" for f in freqs) + " |",
                  "|---|---|" + "---|" * len(freqs)]
        for (clip, drive, level), by in T.items():
            if level != lvl:
                continue
            first = by[("Saturn", freqs[0])]
            cells = [f"{float(by[('Sledge', f)]['thd_pct']):.1f} / {float(by[('Saturn', f)]['thd_pct']):.1f}"
                     f" / {float(by[('Sledge SG 60', f)]['thd_pct']):.1f}" for f in freqs]
            lines.append(f"| {clip} {drive} | {first['style']} {first['saturn_drive']}% | " + " | ".join(cells) + " |")
        lines.append("")
    lines += ["### Fundamental gain (dB), worst over the tones and levels", "",
              "| Sledge | Sledge off | Sledge SG 60 | Saturn |", "|---|---|---|---|"]
    worst = defaultdict(lambda: defaultdict(lambda: 1e9))
    for r in rows:
        k = (r["clip"], r["sledge_drive"])
        worst[k][r["plugin"]] = min(worst[k][r["plugin"]], float(r["fund_gain_db"]))
    for (clip, drive), by in worst.items():
        lines.append(f"| {clip} {drive} | {by['Sledge']:+.1f} | {by['Sledge SG 60']:+.1f} | {by['Saturn']:+.1f} |")
    text = "\n".join(lines) + "\n"
    (out / "lowend.md").write_text(text, encoding="utf-8")
    print(text)


def sweep(args):
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    sledge, saturn = load_sledge(args.sledge), load_saturn(args.saturn)
    fields = ["type", "knob", "level_dbfs", "thd_pct", "gain_db", "h2_dbc", "h3_dbc"]
    for name, p, kinds, setter in (("knob_sweep.csv", sledge, CLIPS, lambda c, k: set_sledge(sledge, c, k)),
                                   ("saturn2_knob.csv", saturn, [s for _, s in PAIRS],
                                    lambda s, k: set_saturn(saturn, s, k / 100.0))):
        rows = []
        for kind in kinds:
            for k in SWEEP_KNOBS:
                setter(kind, k)
                for lvl in SWEEP_LEVELS_DB:
                    t = tone(p, 1000, lvl)
                    rows.append(dict(type=kind, knob=k, level_dbfs=lvl, thd_pct=round(t["thd"], 3),
                                     gain_db=round(t["gain"], 2), h2_dbc=round(t["harm"][2], 1),
                                     h3_dbc=round(t["harm"][3], 1)))
            log(f"{kind} swept")
        with open(out / name, "w", newline="") as fh:
            w = csv.DictWriter(fh, fieldnames=fields)
            w.writeheader()
            w.writerows(rows)


def sweep_summary(out, level=-18.0):
    def load(name):
        d = defaultdict(dict)
        for r in csv.DictReader(open(out / name)):
            if float(r["level_dbfs"]) == level:
                d[r["type"]][float(r["knob"])] = float(r["thd_pct"])
        return d
    sledge, saturn = load("knob_sweep.csv"), load("saturn2_knob.csv")
    pair = dict(PAIRS)
    lines = [f"### THD (%) at 1 kHz, {level:.0f} dBFS, by knob position (each Sledge type under its Saturn pair)", "",
             "| | " + " | ".join(f"{k:g}" for k in SWEEP_SHOW) + " |", "|---|" + "---|" * len(SWEEP_SHOW)]
    for clip in CLIPS:
        if clip in pair:
            lines.append(f"| Saturn {pair[clip]} | " + " | ".join(f"{saturn[pair[clip]][k]:.1f}" for k in SWEEP_SHOW) + " |")
        lines.append(f"| **{clip}** | " + " | ".join(f"{sledge[clip][k]:.1f}" for k in SWEEP_SHOW) + " |")
    text = "\n".join(lines) + "\n"
    (out / "sweep.md").write_text(text, encoding="utf-8")
    print(text)


def summary(out):
    tones = list(csv.DictReader(open(out / "tones.csv")))
    dis = list(csv.DictReader(open(out / "di.csv")))
    T, D = defaultdict(dict), defaultdict(lambda: defaultdict(list))
    for r in tones:
        T[(r["clip"], r["sledge_drive"])][(r["plugin"], float(r["level_db"]))] = r
    for r in dis:
        D[(r["clip"], r["sledge_drive"])][r["plugin"]].append(r)
    lines = ["### THD (%) at 1 kHz by input level, drive matched at -12 dBFS", "",
             "| Sledge | Saturn 2 | Sledge -24 / -12 / -6 dBFS | Saturn -24 / -12 / -6 dBFS | Saturn gain at -12 |",
             "|---|---|---|---|---|"]
    for (clip, drive), rows in T.items():
        s = [rows[("Sledge", lvl)] for lvl in LEVELS_DB]
        t = [rows[("Saturn", lvl)] for lvl in LEVELS_DB]
        lines.append(f"| {clip} {drive} | {s[0]['style']} {s[0]['saturn_drive']}% | "
                     + " / ".join(f"{float(r['thd_pct']):.1f}" for r in s) + " | "
                     + " / ".join(f"{float(r['thd_pct']):.1f}" for r in t)
                     + f" | {float(t[1]['gain_db']):+.1f} dB |")
    lines += ["", "### Harmonics at -12 dBFS (dBc, Sledge / Saturn) and worst alias below 15 kHz from 5 kHz at -6 dBFS",
              "", "| Sledge | H2 | H3 | H4 | H5 | Alias |", "|---|---|---|---|---|---|"]
    for (clip, drive), rows in T.items():
        s, t = rows[("Sledge", -12.0)], rows[("Saturn", -12.0)]
        cell = lambda c: f"{float(s[c]):.0f} / {float(t[c]):.0f}"  # noqa: E731
        lines.append(f"| {clip} {drive} | " + " | ".join(cell(f"h{m}_dbc") for m in range(2, 6))
                     + f" | {float(rows[('Sledge', -6.0)]['alias5k_dbc']):.0f} / "
                       f"{float(rows[('Saturn', -6.0)]['alias5k_dbc']):.0f} |")
    bands = [c for c in dis[0] if c.startswith("band_")]
    lines += ["", "### DI, mean of the takes (Sledge / Saturn; tone = Sledge minus Saturn, both at equal loudness, dB)",
              "", "| Sledge | Level change (LU) | Crest (dB) | "
              + " | ".join(b[5:].replace("_", "-") + " Hz" for b in bands) + " |",
              "|---|---|---|" + "---|" * len(bands)]
    mean = lambda rows, c: sum(float(r[c]) for r in rows) / len(rows)  # noqa: E731
    for (clip, drive), by in D.items():
        s, t = by["Sledge"], by["Saturn"]
        lines.append(f"| {clip} {drive} | {mean(s, 'd_lufs'):+.1f} / {mean(t, 'd_lufs'):+.1f} | "
                     f"{mean(s, 'crest_db'):.1f} / {mean(t, 'crest_db'):.1f} | "
                     + " | ".join(f"{mean(s, b) - mean(t, b):+.1f}" for b in bands) + " |")
    text = "\n".join(lines) + "\n"
    (out / "summary.md").write_text(text, encoding="utf-8")
    print(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--di", action="append", default=[], help="file[:start s[:length s]], 44.1 kHz")
    ap.add_argument("--sledge", default=str(SLEDGE), help="Sledge's VST3 binary (inside the bundle)")
    ap.add_argument("--saturn", default=str(SATURN))
    ap.add_argument("--summary", action="store_true", help="only print the tables from an earlier run")
    ap.add_argument("--freqs", help="low tones instead of the 1 kHz / DI run, e.g. 40,50,60,80,100")
    ap.add_argument("--sweep", action="store_true",
                    help="THD by knob position instead: every Sledge clip type and every paired Saturn style")
    args = ap.parse_args()
    if args.sweep:
        if not args.summary:
            sweep(args)
        sweep_summary(Path(args.out))
        return
    if args.freqs:
        if not args.summary:
            lowend(args)
        lowend_summary(Path(args.out))
        return
    if not args.summary:
        if not args.di:
            ap.error("give at least one --di")
        measure(args)
    summary(Path(args.out))


if __name__ == "__main__":
    main()
