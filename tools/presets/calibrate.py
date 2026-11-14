#!/usr/bin/env python3
"""Measures every generated factory preset with racso_render and derives per-preset volume trims
(tools/presets/trims.json) for a consistent loudness across the bank.

Each preset renders the reference test chord (C4 E4 G4, 3 s, 48 kHz). The loudness measure is the
loudest 400 ms RMS window (both channels); the trim moves it toward TARGET_RMS_DB, but never lets
the peak before the safety limiter rise above PEAK_CEILING_DB (so the limiter stays idle). A patch's
`level` (make_presets.P) offsets both, e.g. for plucks whose attacks stack up in dense chords.

    python tools/presets/calibrate.py [--apply] [--exe path/to/racso_render.exe]

Without --apply it only prints the table. With --apply it updates trims.json and re-runs
make_presets.py.
"""

import argparse
import json
import re
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
TRIMS = HERE / "trims.json"
TARGET_RMS_DB = -20.0
PEAK_CEILING_DB = -5.0
PEAK_FLOOR_DB = -13.0

sys.path.insert(0, str(HERE))
import make_presets  # noqa: E402


def read_wav(path):
    with wave.open(str(path), "rb") as w:
        n, ch, width = w.getnframes(), w.getnchannels(), w.getsampwidth()
        raw = np.frombuffer(w.readframes(n), dtype=np.uint8)
    assert width == 3
    b = raw.reshape(-1, 3).astype(np.int32)
    v = (b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16))
    v = np.where(v >= 1 << 23, v - (1 << 24), v)
    return (v / float(1 << 23)).reshape(-1, ch)


def loudest_rms_db(x, sr=48000, win=0.4):
    m = (x ** 2).mean(axis=1)
    n = int(win * sr)
    c = np.concatenate([[0.0], np.cumsum(m)])
    r = (c[n:] - c[:-n]) / n
    return 10 * np.log10(max(r.max(), 1e-20))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--exe", default=str(ROOT / "build" / "tools" / "render" / "Release" / "racso_render.exe"))
    args = ap.parse_args()

    trims = json.loads(TRIMS.read_text()) if TRIMS.exists() else {}
    new_trims = {}
    with tempfile.TemporaryDirectory() as tmp:
        print(f"{'preset':22} {'peak':>7} {'preLim':>7} {'rms400':>7} {'trim':>6} -> {'new':>6}")
        for p in make_presets.BANK:
            name = p["name"]
            out = Path(tmp) / (name + ".wav")
            r = subprocess.run([args.exe, "--patch", str(make_presets.PRESET_DIR / (name + ".racso")),
                                "--notes", "60,64,67", "--dur", "3", "--sr", "48000", "--out", str(out)],
                               capture_output=True, text=True)
            m = re.search(r"peak\s+(-?[\d.]+) dBFS\s+pre-limiter\s+(-?[\d.]+) dBFS", r.stdout)
            if not m:
                print(name, "render failed:", r.stdout, r.stderr)
                continue
            peak, pre = float(m.group(1)), float(m.group(2))
            rms = loudest_rms_db(read_wav(out))
            old = trims.get(name, 0.0)
            delta = TARGET_RMS_DB + p["level"] - rms
            delta = min(delta, PEAK_CEILING_DB + p["level"] - pre)  # limiter stays idle
            delta = max(delta, PEAK_FLOOR_DB - pre) if pre + delta < PEAK_FLOOR_DB else delta
            new = round(old + delta, 1)
            new_trims[name] = new
            flag = "" if r.returncode == 0 else "  RENDER FAILED (NaN/Inf, DC or clipping)"
            print(f"{name:22} {peak:7.2f} {pre:7.2f} {rms:7.2f} {old:6.1f} -> {new:6.1f}{flag}")

    if args.apply:
        TRIMS.write_text(json.dumps(new_trims, indent=2, sort_keys=True) + "\n")
        make_presets.main()


if __name__ == "__main__":
    main()
