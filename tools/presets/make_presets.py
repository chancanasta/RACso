#!/usr/bin/env python3
"""Generates RACso's factory preset bank (assets/presets/*.racso) and the ordered preset list in
src/plugin/CMakeLists.txt.

Every patch is an original RACso sound design. Each one starts from Init.racso (every parameter
at its Init value, Init's custom wave recipes) and overrides what it needs; custom wave slots that
a patch uses are replaced with the harmonic recipes defined below.

    python tools/presets/make_presets.py            # write the bank + update the CMake list
    python tools/presets/calibrate.py               # re-measure levels -> tools/presets/trims.json

The per-patch output volume is `vol` (dB) plus the trim in trims.json, which calibrate.py derives
from rendered levels so that the bank plays at a consistent loudness.
"""

import json
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PRESET_DIR = ROOT / "assets" / "presets"
CMAKE = ROOT / "src" / "plugin" / "CMakeLists.txt"
TRIMS = Path(__file__).resolve().parent / "trims.json"
AUTHOR = "RACso"
CATEGORIES = ["Bass", "Lead", "Pad", "Keys", "Arp", "FX"]

# ---- choice indices (same order as src/dsp/Choices.h / Tempo.h) --------------------------------
SAW, PULSE, TRI, SINE = 0, 1, 2, 3
def CUSTOM(n): return 3 + n  # Custom1..Custom8 -> 4..11
POLY, MONO, DUO = 0, 1, 2
G_OFF, G_ALWAYS, G_LEGATO = 0, 1, 2
G_TIME, G_RATE = 0, 1
WHITE, PINK = 0, 1
LP24, HP24, BP, NOTCH, LP12 = 0, 1, 2, 3, 4
L_SINE, L_TRI, L_SAWUP, L_SAWDN, L_SQUARE, L_SH, L_SMOOTH = range(7)
A_UP, A_DOWN, A_UPDOWN, A_ORDER, A_RANDOM = range(5)
CH_TWO, CH_FOUR = 0, 1
PAN_CENTRE, PAN_ALT, PAN_SPREAD = 0, 1, 2
ME_AD, ME_AR = 0, 1
D = {"1/32T": 0, "1/32": 1, "1/16T": 2, "1/32D": 3, "1/16": 4, "1/8T": 5, "1/16D": 6, "1/8": 7,
     "1/4T": 8, "1/8D": 9, "1/4": 10, "1/2T": 11, "1/4D": 12, "1/2": 13, "1/2D": 14, "1bar": 15,
     "2bars": 16, "4bars": 17, "8bars": 18}

SRC = {n: i for i, n in enumerate(
    ["none", "lfo1", "lfo2", "fenv", "aenv", "menv", "vel", "key", "wheel", "at", "expr", "bend",
     "m1", "m2", "m3", "m4", "rnd"])}
DST = {n: i for i, n in enumerate(
    ["none", "o1pitch", "o2pitch", "o1shape", "o2shape", "o1pw", "o2pw", "mix", "ring", "noise",
     "cutoff", "res", "sep", "drive", "amp", "pan", "lfo1rate", "lfo2rate", "envrate", "chorus",
     "delay", "reverb"])}

# ---- harmonic recipes (32 harmonics, normalised to a peak of 1) --------------------------------
H = 32


def norm(h):
    m = max(abs(x) for x in h) or 1.0
    return [round(max(0.0, x / m), 5) for x in h]


def recipe_hollow():
    # odd harmonics with a steeper-than-square roll-off and a whisper of the 2nd
    return norm([(1.0 / (n ** 1.4)) if n % 2 == 1 else (0.08 if n == 2 else 0.0) for n in range(1, H + 1)])


def recipe_formant(centre, width, base=1.0, tilt=1.0):
    # fundamental plus a resonant bump around harmonic `centre`
    return norm([base / (n ** tilt) + 0.9 * math.exp(-((n - centre) / width) ** 2) for n in range(1, H + 1)])


def recipe_drawbars(levels):
    # levels: {harmonic: level}
    h = [0.0] * H
    for k, v in levels.items():
        h[k - 1] = v
    return norm(h)


def recipe_sparse_bell():
    return recipe_drawbars({1: 1.0, 3: 0.35, 5: 0.5, 9: 0.42, 14: 0.3, 19: 0.22, 27: 0.12})


def recipe_metal():
    primes = [2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31]
    return recipe_drawbars({1: 0.7, **{p: 1.0 / math.sqrt(p) * 1.6 for p in primes}})


def recipe_comb(skip):
    # saw-like spectrum with every `skip`-th harmonic removed
    return norm([0.0 if n % skip == 0 else 1.0 / n for n in range(1, H + 1)])


def recipe_glass():
    return norm([1.0 if n == 1 else (0.55 / math.sqrt(n) if n in (4, 8, 12, 16, 24, 32) else 0.0) for n in range(1, H + 1)])


def recipe_reed():
    # bright, nasal: rising to the 3rd-5th harmonics then falling
    return norm([(n ** 0.8) * math.exp(-n / 3.2) for n in range(1, H + 1)])


def recipe_soft_square():
    return norm([(1.0 / n ** 2) if n % 2 == 1 else 0.0 for n in range(1, H + 1)])


WAVES = {
    "hollow": recipe_hollow(),
    "ah": recipe_formant(7.5, 2.2, 1.0, 1.2),
    "oo": recipe_formant(3.0, 1.2, 1.0, 1.6),
    "ee": recipe_formant(13.0, 3.0, 0.8, 1.3),
    "organ": recipe_drawbars({1: 1.0, 2: 0.8, 3: 0.6, 4: 0.7, 6: 0.45, 8: 0.5, 10: 0.2, 12: 0.25, 16: 0.15}),
    "flute_organ": recipe_drawbars({1: 1.0, 2: 0.35, 4: 0.5, 8: 0.2}),
    "bell": recipe_sparse_bell(),
    "metal": recipe_metal(),
    "comb3": recipe_comb(3),
    "comb4": recipe_comb(4),
    "glass": recipe_glass(),
    "reed": recipe_reed(),
    "softsq": recipe_soft_square(),
}


# ---- patch helpers ------------------------------------------------------------------------------
def base_patch():
    root = ET.parse(PRESET_DIR / "Init.racso").getroot()
    params = {p.get("id"): float(p.get("v")) for p in root.find("Params")}
    waves = {}
    for w in root.find("Waves"):
        waves[int(w.get("slot"))] = [float(x) for x in w.get("h").split()]
    return params, waves


def mods(*slots):
    """mods(("lfo1", "cutoff", 0.3), ...) -> mod slot parameters (unused slots stay None)."""
    out = {}
    for i, (s, d, a) in enumerate(slots, start=1):
        out[f"mod{i}.src"] = SRC[s]
        out[f"mod{i}.dst"] = DST[d]
        out[f"mod{i}.amt"] = a
    return out


def macro(m, *targets, value=0.0):
    out = {f"macro{m}": value}
    for k, (d, a) in enumerate(targets, start=1):
        out[f"macro{m}.dst{k}"] = DST[d]
        out[f"macro{m}.amt{k}"] = a
    return out


def std_macros(motion=(("sep", 0.5),), space=(("reverb", 0.4), ("delay", 0.3))):
    """Macro 1 Tone, 2 Space, 3 Motion (per patch), 4 Grit: the same idea across the bank."""
    p = {}
    p.update(macro(1, ("cutoff", 0.35), ("res", 0.15)))
    p.update(macro(2, *space))
    p.update(macro(3, *motion))
    p.update(macro(4, ("drive", 0.4), ("ring", 0.15)))
    return p


FX_OFF = {"chorus.on": 0, "delay.on": 0, "reverb.on": 0}


def chorus(mix=0.35, depth=0.5, rate=0.6, mode=CH_TWO):
    return {"chorus.on": 1, "chorus.mix": mix, "chorus.depth": depth, "chorus.rate": rate, "chorus.mode": mode}


def delay(div_l="1/8D", div_r="1/4", fb=0.35, mix=0.25, pingpong=0, lp=6000.0, hp=150.0, duck=0.0):
    return {"delay.on": 1, "delay.sync": 1, "delay.divL": D[div_l], "delay.divR": D[div_r], "delay.feedback": fb,
            "delay.mix": mix, "delay.pingpong": pingpong, "delay.lowpass": lp, "delay.highpass": hp, "delay.duck": duck}


def reverb(mix=0.25, decay=2.5, size=0.6, predelay=0.02, damping=0.4, mod=0.3):
    return {"reverb.on": 1, "reverb.mix": mix, "reverb.decay": decay, "reverb.size": size,
            "reverb.predelay": predelay, "reverb.damping": damping, "reverb.mod": mod}


def amp(a, d, s, r):
    return {"aenv.attack": a, "aenv.decay": d, "aenv.sustain": s, "aenv.release": r}


def fenv(a, d, s, r, delay_s=0.0):
    return {"fenv.attack": a, "fenv.decay": d, "fenv.sustain": s, "fenv.release": r, "fenv.delay": delay_s}


def flt(mode, cutoff, res=0.15, sep=0.0, env=0.35, key=0.5, drive=0.0, lfo=0.0, lfo_src=0):
    return {"flt.mode": mode, "flt.cutoff": cutoff, "flt.res": res, "flt.sep": sep, "flt.envAmt": env,
            "flt.keytrack": key, "flt.drive": drive, "flt.lfoAmt": lfo, "flt.lfoSrc": lfo_src}


def osc(w1=SAW, w2=PULSE, shape1=0.0, shape2=0.0, pw1=0.5, pw2=0.5, oct2=0, semi2=0, fine2=7.0, sync=0):
    return {"osc1.wave": w1, "osc2.wave": w2, "osc1.shape": shape1, "osc2.shape": shape2, "osc1.pw": pw1,
            "osc2.pw": pw2, "osc2.octave": oct2, "osc2.semi": semi2, "osc2.fine": fine2, "osc2.sync": sync}


def lfo(n, wave=L_TRI, rate=4.0, sync=0, div="1/4", fade=0.0, retrig=0, poly=1, to_pitch=0.0):
    return {f"lfo{n}.wave": wave, f"lfo{n}.rate": rate, f"lfo{n}.sync": sync, f"lfo{n}.div": D[div],
            f"lfo{n}.fade": fade, f"lfo{n}.retrig": retrig, f"lfo{n}.poly": poly, f"lfo{n}.toPitch": to_pitch}


def voice(mode=POLY, poly=8, unison=1, detune=15.0, spread=0.5, legato=0, glide=G_OFF, glide_time=0.1,
          glide_type=G_TIME, pan=PAN_CENTRE, octave=0):
    return {"voice.mode": mode, "voice.poly": poly, "voice.unison": unison, "voice.uniDetune": detune,
            "voice.uniSpread": spread, "voice.legato": legato, "glide.mode": glide, "glide.time": glide_time,
            "glide.type": glide_type, "out.panMode": pan, "master.octave": octave}


def arp(mode=A_UP, octaves=1, div="1/16", gate=0.6, swing=0.0, latch=0, tempo=120.0):
    return {"arp.on": 1, "arp.mode": mode, "arp.octaves": octaves, "arp.sync": 1, "arp.div": D[div],
            "arp.gate": gate, "arp.swing": swing, "arp.latch": latch, "tempo.internal": tempo}


def mix(balance=0.5, ring=0.0, noise=0.0, noise_type=WHITE):
    return {"mix.balance": balance, "mix.ring": ring, "mix.noise": noise, "mix.noiseType": noise_type}


def P(name, category, desc, *parts, vol=-6.0, level=0.0, waves=None, chord=None):
    """level: loudness offset (dB) calibrate.py applies to its target, e.g. for patches whose
    simultaneous attacks stack up in dense chords."""
    params = {}
    for part in parts:
        params.update(part)
    return {"name": name, "category": category, "desc": desc, "params": params, "vol": vol, "level": level,
            "waves": waves or {}, "chord": chord or []}


# ---- the bank -----------------------------------------------------------------------------------
BANK = [
    # ---------------------------------------------------------------- Bass
    P("Rubber Floor", "Bass", "Round mono bass: saw over a sub pulse, driven LP24 with a snappy filter envelope.",
      voice(MONO, legato=1, octave=-1), osc(SAW, PULSE, pw2=0.35, oct2=-1, fine2=0.0), mix(0.45),
      flt(LP24, 170.0, 0.42, env=0.62, key=0.4, drive=7.0), fenv(0.001, 0.26, 0.12, 0.12),
      amp(0.001, 0.5, 0.75, 0.09), FX_OFF,
      mods(("vel", "cutoff", 0.15), ("wheel", "cutoff", 0.4)), std_macros()),
    P("Hollow Thump", "Bass", "Woody mono bass on a custom odd-harmonic wave that morphs on every hit (mod env -> shape).",
      voice(MONO, octave=-1), osc(CUSTOM(1), SINE, oct2=-1, fine2=0.0), mix(0.35),
      flt(LP24, 420.0, 0.2, env=0.4, key=0.6), fenv(0.001, 0.18, 0.0, 0.1),
      {"menv.attack": 0.001, "menv.decay": 0.35, "menv.mode": ME_AD},
      amp(0.001, 0.35, 0.55, 0.08), FX_OFF,
      mods(("menv", "o1shape", 0.8), ("vel", "amp", 0.2)), std_macros(motion=(("o1shape", 0.6),)),
      waves={1: "hollow", 2: "softsq"}),
    P("Duo Growler", "Bass", "Duo mode: low key on osc 1, high key on osc 2, through a driven band-pass pair with wide separation.",
      voice(DUO, legato=1, glide=G_LEGATO, glide_time=0.07, octave=-1), osc(SAW, SAW, fine2=0.0), mix(0.5),
      flt(BP, 650.0, 0.45, sep=1.3, env=0.45, key=0.3, drive=10.0), fenv(0.002, 0.4, 0.3, 0.2),
      lfo(1, L_TRI, 0.35, poly=0), {"flt.lfoAmt": 0.15},
      amp(0.002, 0.4, 0.85, 0.1), FX_OFF,
      mods(("wheel", "sep", 0.5), ("at", "cutoff", 0.3)), std_macros(motion=(("sep", -0.4),))),
    P("Gravel Glide", "Bass", "Gliding mono bass; osc 2 synced an octave up and swept by the mod envelope, pulse width breathing on an LFO.",
      voice(MONO, glide=G_ALWAYS, glide_time=0.12, octave=-1), osc(PULSE, SAW, pw1=0.22, oct2=1, fine2=0.0, sync=1),
      mix(0.45, noise=0.04), flt(LP24, 380.0, 0.3, env=0.5, key=0.5, drive=4.0), fenv(0.001, 0.3, 0.2, 0.12),
      {"menv.attack": 0.001, "menv.decay": 0.4, "menv.mode": ME_AD},
      lfo(1, L_SINE, 0.7, poly=0), amp(0.001, 0.4, 0.8, 0.1), FX_OFF,
      mods(("menv", "o2pitch", 0.3), ("lfo1", "o1pw", 0.25), ("wheel", "o2pitch", 0.25)), std_macros()),
    P("Velvet Root", "Bass", "Soft sub bass: sine and triangle into a gentle LP12, Macro 1 opens it, Macro 4 adds drive.",
      voice(POLY, poly=4, octave=-1), osc(SINE, TRI, oct2=0, fine2=4.0), mix(0.5),
      flt(LP12, 900.0, 0.05, env=0.15, key=0.3), fenv(0.005, 0.5, 0.4, 0.2),
      amp(0.003, 0.6, 0.85, 0.22), FX_OFF,
      mods(("vel", "amp", 0.15)), std_macros(motion=(("mix", 0.4),))),
    P("Notch Knuckle", "Bass", "Detuned saws through the notch filter: the envelope drags the notch down the spectrum.",
      voice(MONO, legato=1, octave=-1), osc(SAW, SAW, fine2=12.0), mix(0.5),
      flt(NOTCH, 1800.0, 0.45, sep=1.6, env=-0.45, key=0.4), fenv(0.001, 0.35, 0.0, 0.2),
      amp(0.001, 0.5, 0.8, 0.1), FX_OFF,
      mods(("wheel", "sep", -0.5), ("vel", "cutoff", -0.15)), std_macros(motion=(("sep", 0.6),))),
    P("Engine Room", "Bass", "Pulse bass with the filter envelope repeating on 1/16 notes: a chugging rhythmic low end.",
      voice(MONO, octave=-1), osc(PULSE, PULSE, pw1=0.4, pw2=0.25, oct2=-1, fine2=3.0), mix(0.5),
      flt(LP24, 260.0, 0.5, env=0.55, key=0.4, drive=5.0), fenv(0.001, 0.09, 0.0, 0.05),
      {"fenv.repeat": 1, "fenv.repeatSync": 1, "fenv.repeatDiv": D["1/16"], "tempo.internal": 124.0},
      amp(0.001, 0.3, 0.9, 0.1), FX_OFF,
      mods(("wheel", "envrate", 0.33)), std_macros()),

    # ---------------------------------------------------------------- Lead
    P("Neon Wire", "Lead", "Classic gliding saw lead: delayed vibrato fades in, mod wheel brightens, dotted delay.",
      voice(MONO, legato=1, glide=G_LEGATO, glide_time=0.06), osc(SAW, SAW, fine2=8.0, oct2=0), mix(0.5),
      flt(LP24, 2400.0, 0.3, env=0.3, key=0.6), fenv(0.005, 0.5, 0.5, 0.3),
      lfo(1, L_SINE, 5.5, fade=0.8, to_pitch=0.25),
      amp(0.004, 0.4, 0.9, 0.25), FX_OFF, chorus(0.2), delay("1/8D", "1/4", 0.3, 0.2),
      mods(("wheel", "cutoff", 0.4), ("at", "o1pitch", 0.02)), std_macros()),
    P("Copper Whistle", "Lead", "Airy custom 'ah' formant wave plus sine through a band-pass pair, vibrato and room.",
      voice(MONO, legato=1, glide=G_LEGATO, glide_time=0.05), osc(CUSTOM(1), SINE, oct2=1, fine2=0.0), mix(0.4, noise=0.05),
      flt(BP, 1100.0, 0.3, sep=1.8, env=0.25, key=0.8), fenv(0.02, 0.6, 0.6, 0.3),
      lfo(1, L_SINE, 5.2, fade=0.5, to_pitch=0.18),
      amp(0.03, 0.3, 0.9, 0.3), FX_OFF, reverb(0.25, 2.0),
      mods(("wheel", "o1shape", 0.8), ("vel", "cutoff", 0.15)), std_macros(motion=(("o1shape", 0.7),)),
      waves={1: "ah", 2: "ee"}),
    P("Split Signal", "Lead", "Duo lead: hold two keys and each oscillator takes one, glide between, LP24 with bite.",
      voice(DUO, legato=1, glide=G_LEGATO, glide_time=0.09), osc(SAW, PULSE, pw2=0.3, fine2=0.0), mix(0.5),
      flt(LP24, 1900.0, 0.35, env=0.35, key=0.6, drive=3.0), fenv(0.003, 0.45, 0.45, 0.25),
      lfo(1, L_TRI, 5.0, fade=1.0, to_pitch=0.15),
      amp(0.003, 0.3, 0.9, 0.2), FX_OFF, chorus(0.15), delay("1/4", "1/4D", 0.3, 0.18),
      mods(("wheel", "cutoff", 0.35), ("lfo1", "o2pw", 0.2)), std_macros()),
    P("Glass Throat", "Lead", "Vocal lead: a custom 'oo' wave morphs into 'ee' on a slow LFO (shape morph), resonant LP12.",
      voice(MONO, legato=1, glide=G_LEGATO, glide_time=0.07), osc(CUSTOM(3), TRI, oct2=1, fine2=5.0), mix(0.3),
      flt(LP12, 2800.0, 0.45, env=0.2, key=0.6), fenv(0.01, 0.5, 0.6, 0.3),
      lfo(2, L_SINE, 0.25, poly=0), lfo(1, L_SINE, 5.0, fade=0.7, to_pitch=0.2),
      amp(0.01, 0.4, 0.9, 0.3), FX_OFF, chorus(0.3, 0.6), delay("1/8D", "1/4", 0.35, 0.2),
      mods(("lfo2", "o1shape", 0.5), ("wheel", "o1shape", 0.5)), {"osc1.shape": 0.5},
      std_macros(motion=(("o1shape", 0.5),)),
      waves={3: "oo", 4: "ee"}),
    P("Wide Arc", "Lead", "Mono unison lead: four detuned saws spread across the stereo field, slightly driven.",
      voice(MONO, legato=1, unison=4, detune=28.0, spread=0.85, glide=G_LEGATO, glide_time=0.04),
      osc(SAW, SAW, oct2=-1, fine2=0.0), mix(0.4),
      flt(LP24, 4200.0, 0.2, env=0.25, key=0.5, drive=4.0), fenv(0.005, 0.6, 0.6, 0.3),
      amp(0.005, 0.3, 0.9, 0.3), FX_OFF, delay("1/4", "1/8D", 0.35, 0.18), reverb(0.15, 1.8),
      mods(("wheel", "cutoff", 0.3)), std_macros()),
    P("Comet Tail", "Lead", "Pitch-blip attack (filter env -> pitch), PWM pulse and a long ping-pong delay trail.",
      voice(MONO, glide=G_ALWAYS, glide_time=0.25, glide_type=G_RATE), osc(PULSE, PULSE, pw1=0.3, pw2=0.6, fine2=6.0),
      mix(0.5), flt(LP24, 3000.0, 0.25, env=0.3, key=0.5), fenv(0.001, 0.12, 0.6, 0.3),
      {"fenv.toPitch": 7.0}, lfo(1, L_TRI, 0.8, poly=0),
      amp(0.002, 0.3, 0.9, 0.4), FX_OFF, delay("1/8D", "1/4D", 0.55, 0.3, pingpong=1, lp=4500.0),
      reverb(0.2, 3.0), mods(("lfo1", "o1pw", 0.3), ("lfo1", "o2pw", -0.3)), std_macros()),
    P("Twin Fang", "Lead", "Hard-sync lead: osc 2 synced to osc 1 and swept by the mod envelope; the wheel sweeps it further.",
      voice(MONO, legato=1, glide=G_LEGATO, glide_time=0.05), osc(SAW, SAW, oct2=1, fine2=0.0, sync=1), mix(0.6),
      flt(LP24, 5200.0, 0.2, env=0.25, key=0.4, drive=5.0), fenv(0.002, 0.4, 0.5, 0.2),
      {"menv.attack": 0.001, "menv.decay": 0.6, "menv.mode": ME_AD},
      amp(0.002, 0.3, 0.9, 0.2), FX_OFF, delay("1/8", "1/8D", 0.25, 0.15),
      mods(("menv", "o2pitch", 0.4), ("wheel", "o2pitch", 0.4)), std_macros(motion=(("o2pitch", 0.3),))),

    # ---------------------------------------------------------------- Pad
    P("Slow Tide", "Pad", "Warm detuned saw pad, the LP24 slowly breathing on a triangle LFO, four-voice chorus and hall.",
      voice(POLY, poly=10, pan=PAN_SPREAD), osc(SAW, SAW, fine2=9.0), mix(0.5),
      flt(LP24, 950.0, 0.25, env=0.3, key=0.4, lfo=0.22), fenv(1.8, 2.0, 0.5, 2.0),
      lfo(1, L_TRI, 0.12, poly=0), amp(1.2, 1.5, 0.9, 2.4), FX_OFF,
      chorus(0.45, 0.6, 0.35, CH_FOUR), reverb(0.35, 5.0, 0.8, 0.03),
      mods(("wheel", "cutoff", 0.3)), std_macros(motion=(("sep", 0.5),))),
    P("Paper Lanterns", "Pad", "Sparse bell-like custom partials through a wide band-pass (2 oct separation); each note pans at random.",
      voice(POLY, poly=10), osc(CUSTOM(5), TRI, oct2=1, fine2=4.0), mix(0.4),
      flt(BP, 1300.0, 0.2, sep=2.0, env=0.2, key=0.6), fenv(0.6, 1.5, 0.6, 1.5),
      amp(0.7, 1.0, 0.85, 2.0), FX_OFF, chorus(0.3), reverb(0.4, 4.0, 0.75, 0.05),
      mods(("rnd", "pan", 0.6), ("rnd", "cutoff", 0.08)), std_macros(motion=(("sep", -0.5),)),
      waves={5: "bell", 6: "glass"}),
    P("Northern Hum", "Pad", "A slow LFO sweeps a notch through saw and pulse; spread voices and chorus.",
      voice(POLY, poly=10, pan=PAN_SPREAD), osc(SAW, PULSE, pw2=0.4, fine2=-6.0), mix(0.5),
      flt(NOTCH, 1100.0, 0.35, sep=1.0, env=0.1, key=0.3, lfo=0.35), fenv(1.0, 2.0, 0.6, 2.0),
      lfo(1, L_SINE, 0.09, poly=0), lfo(2, L_TRI, 0.3, poly=0),
      amp(0.9, 1.0, 0.9, 2.2), FX_OFF, chorus(0.4, 0.5, 0.3, CH_FOUR), reverb(0.3, 3.5),
      mods(("lfo2", "sep", 0.25)), std_macros(motion=(("sep", 0.6),))),
    P("Dust Cathedral", "Pad", "Three-voice unison custom organ wave, long pre-delayed reverb: big and still.",
      voice(POLY, poly=8, unison=3, detune=18.0, spread=0.8), osc(CUSTOM(2), CUSTOM(2), oct2=1, fine2=3.0), mix(0.4),
      flt(LP24, 2000.0, 0.15, env=0.15, key=0.3), fenv(1.5, 2.5, 0.7, 3.0),
      amp(1.5, 2.0, 0.9, 3.5), FX_OFF, reverb(0.45, 8.0, 0.95, 0.06, 0.55),
      mods(("wheel", "cutoff", 0.3)), std_macros(motion=(("o1shape", 0.6),)),
      waves={2: "organ", 3: "flute_organ"}),
    P("Moss Choir", "Pad", "Choir-like pad: a custom 'ah' wave morphs to 'oo' and back on a slow LFO (shape morph).",
      voice(POLY, poly=10, pan=PAN_ALT), osc(CUSTOM(6), CUSTOM(6), fine2=7.0), mix(0.5),
      flt(LP12, 3500.0, 0.1, env=0.1, key=0.4), fenv(0.8, 1.5, 0.7, 2.0),
      lfo(1, L_SINE, 0.18, poly=0), lfo(2, L_SINE, 4.8, fade=1.5, to_pitch=0.08),
      amp(0.8, 1.0, 0.9, 2.2), FX_OFF, chorus(0.5, 0.7, 0.4, CH_FOUR), reverb(0.35, 4.5, 0.8, 0.03),
      mods(("lfo1", "o1shape", 0.45), ("lfo1", "o2shape", -0.45)), {"osc1.shape": 0.45, "osc2.shape": 0.45},
      std_macros(motion=(("o1shape", 0.5), ("o2shape", 0.5))),
      waves={6: "ah", 7: "oo"}),
    P("Amber Drift", "Pad", "Free-running filter envelope repeat (0.35 Hz) gently pulses a resonant LP24; PWM pulses and delay.",
      voice(POLY, poly=10, pan=PAN_SPREAD), osc(PULSE, PULSE, pw1=0.35, pw2=0.6, fine2=8.0), mix(0.5),
      flt(LP24, 700.0, 0.4, env=0.35, key=0.4), fenv(1.0, 1.4, 0.3, 1.5),
      {"fenv.repeat": 1, "fenv.repeatSync": 0, "fenv.repeatRate": 0.35},
      lfo(1, L_TRI, 0.4), amp(1.0, 1.0, 0.9, 2.0), FX_OFF,
      chorus(0.3), delay("1/4D", "1/2", 0.4, 0.22, lp=3500.0), reverb(0.25, 3.0),
      mods(("lfo1", "o1pw", 0.2), ("lfo1", "o2pw", -0.2)), std_macros(motion=(("envrate", 0.4),))),
    P("Static Bloom", "Pad", "Saws and pink noise; a slow-attack filter envelope blooms a band-pass open over three seconds.",
      voice(POLY, poly=10, pan=PAN_SPREAD), osc(SAW, SAW, oct2=1, fine2=-9.0), mix(0.5, noise=0.25, noise_type=PINK),
      flt(BP, 500.0, 0.3, sep=1.2, env=0.55, key=0.3), fenv(3.0, 3.0, 0.6, 2.5),
      amp(1.4, 1.0, 0.9, 2.5), FX_OFF, chorus(0.35, 0.6, 0.25, CH_FOUR), reverb(0.4, 6.0, 0.85, 0.04),
      mods(("wheel", "noise", 0.3)), std_macros(motion=(("sep", 0.5),))),

    # ---------------------------------------------------------------- Keys
    P("Felt Bells", "Keys", "Sine and a custom bell recipe, a fifth above; velocity opens the filter, short shimmer room.",
      voice(POLY, poly=12), osc(SINE, CUSTOM(5), semi2=7, oct2=1, fine2=2.0), mix(0.55),
      flt(LP12, 3500.0, 0.1, env=0.3, key=1.0), fenv(0.001, 1.2, 0.2, 1.0),
      {"vel.envAmt": 0.6, "vel.amp": 0.6},
      amp(0.001, 1.8, 0.0, 1.2), FX_OFF, chorus(0.25), reverb(0.25, 2.2),
      mods(("vel", "o2shape", 0.4)), std_macros(motion=(("o2shape", 0.6),)),
      waves={5: "bell", 6: "glass"}),
    P("Tin Organ", "Keys", "Drawbar-style custom organ wave, instant envelopes, fast chorus as a rotary hint, key-click noise.",
      voice(POLY, poly=12), osc(CUSTOM(2), CUSTOM(3), oct2=1, fine2=2.0), mix(0.45, noise=0.02),
      flt(LP12, 7000.0, 0.0, env=0.08, key=0.3), fenv(0.001, 0.03, 0.0, 0.02),
      lfo(1, L_SINE, 6.2, to_pitch=0.04, poly=0),
      amp(0.003, 0.1, 1.0, 0.06), FX_OFF, chorus(0.45, 0.4, 4.2), reverb(0.15, 1.5),
      mods(("wheel", "chorus", 0.4)), std_macros(motion=(("o1shape", 0.8),)),
      waves={2: "organ", 3: "flute_organ"}),
    P("Pluck Garden", "Keys", "Bright plucks: saw and triangle with a deep, fast filter decay and a dotted-eighth echo.",
      voice(POLY, poly=12), osc(SAW, TRI, oct2=1, fine2=5.0), mix(0.55),
      flt(LP24, 380.0, 0.2, env=0.62, key=0.6), fenv(0.003, 0.28, 0.0, 0.25),
      amp(0.002, 0.7, 0.0, 0.5), FX_OFF, delay("1/8D", "1/4", 0.35, 0.22), reverb(0.15, 1.8),
      mods(("rnd", "cutoff", 0.08), ("vel", "cutoff", 0.2)), std_macros(), level=-2.5),
    P("Quartz Keys", "Keys", "Electric-piano flavour: narrow pulse plus a sine octave, velocity-sensitive tone, warm chorus.",
      voice(POLY, poly=12), osc(PULSE, SINE, pw1=0.28, oct2=1, fine2=1.0), mix(0.5),
      flt(LP24, 1600.0, 0.15, env=0.4, key=0.7), fenv(0.001, 0.9, 0.25, 0.5),
      {"vel.envAmt": 0.7, "vel.amp": 0.7},
      amp(0.001, 2.0, 0.25, 0.5), FX_OFF, chorus(0.4, 0.5, 0.8), reverb(0.15, 1.6),
      mods(("vel", "o1pw", -0.15)), std_macros()),
    P("Mallet Field", "Keys", "Struck mallets: triangle and a custom metal wave, a quick pitch drop on the strike, band-pass colour.",
      voice(POLY, poly=12), osc(TRI, CUSTOM(4), oct2=1, fine2=0.0), mix(0.4),
      flt(BP, 700.0, 0.25, sep=2.4, env=0.35, key=0.8), fenv(0.001, 0.08, 0.0, 0.1),
      {"fenv.toPitch": 1.5}, amp(0.001, 0.9, 0.0, 0.7), FX_OFF, reverb(0.3, 2.5),
      mods(("vel", "o2shape", 0.3), ("vel", "mix", -0.2)), std_macros(motion=(("o2shape", 0.6),)),
      waves={4: "metal", 5: "glass"}),
    P("Brass Ribbon", "Keys", "Poly brass: saws with a swelling filter envelope, slight per-note random detune and chorus.",
      voice(POLY, poly=12), osc(SAW, SAW, fine2=6.0), mix(0.5),
      flt(LP24, 550.0, 0.15, env=0.55, key=0.6), fenv(0.07, 0.7, 0.45, 0.3),
      amp(0.03, 0.5, 0.85, 0.3), FX_OFF, chorus(0.25), reverb(0.15, 2.0),
      mods(("vel", "cutoff", 0.2), ("rnd", "o2pitch", 0.003)), std_macros()),

    # ---------------------------------------------------------------- Arp
    P("Clockwork Rain", "Arp", "Up arpeggio over two octaves of short plucks, synced ping-pong delay.",
      voice(POLY, poly=8), osc(SAW, PULSE, pw2=0.3, fine2=6.0), mix(0.5),
      flt(LP24, 900.0, 0.3, env=0.5, key=0.6), fenv(0.001, 0.18, 0.1, 0.1),
      amp(0.001, 0.25, 0.3, 0.15), arp(A_UP, 2, "1/16", 0.45), FX_OFF,
      delay("1/8D", "1/4", 0.4, 0.25, pingpong=1), reverb(0.15, 2.0),
      mods(("vel", "cutoff", 0.15)), std_macros()),
    P("Chord Machine", "Arp", "Chord memory (minor 7th) on every key, fed to an up/down arp in triplets.",
      voice(POLY, poly=12), osc(PULSE, SAW, pw1=0.4, fine2=5.0), mix(0.5),
      flt(LP24, 1200.0, 0.35, env=0.4, key=0.5), fenv(0.001, 0.2, 0.2, 0.15),
      amp(0.001, 0.3, 0.4, 0.2), arp(A_UPDOWN, 1, "1/16T", 0.5), {"chord.on": 1}, FX_OFF,
      chorus(0.25), delay("1/8", "1/8D", 0.3, 0.18),
      mods(("lfo1", "cutoff", 0.1)), lfo(1, L_TRI, 0.2, poly=0), std_macros(),
      chord=[0, 3, 7, 10]),
    P("Pulse Ladder", "Arp", "Order arp over three octaves with swing; PWM pulses and a resonant envelope.",
      voice(POLY, poly=8), osc(PULSE, PULSE, pw1=0.25, pw2=0.5, oct2=1, fine2=4.0), mix(0.5),
      flt(LP24, 700.0, 0.45, env=0.45, key=0.6), fenv(0.001, 0.15, 0.1, 0.1),
      lfo(1, L_TRI, 0.3, poly=0), amp(0.001, 0.25, 0.4, 0.12), arp(A_ORDER, 3, "1/16", 0.55, swing=0.22),
      FX_OFF, delay("1/8D", "1/4", 0.3, 0.18), mods(("lfo1", "o1pw", 0.25)), std_macros()),
    P("Tidal Steps", "Arp", "Random eighth-note arp; an LFO swings the band-pass separation so every step has its own colour.",
      voice(POLY, poly=8), osc(SAW, CUSTOM(8), oct2=0, fine2=7.0), mix(0.5),
      flt(BP, 1100.0, 0.3, sep=1.0, env=0.35, key=0.5), fenv(0.001, 0.3, 0.2, 0.2),
      lfo(1, L_SINE, 0.15, poly=0), amp(0.001, 0.4, 0.4, 0.3), arp(A_RANDOM, 2, "1/8", 0.7, tempo=100.0),
      FX_OFF, delay("1/4D", "1/8", 0.35, 0.2), reverb(0.3, 3.5),
      mods(("lfo1", "sep", 0.5)), std_macros(motion=(("sep", 0.5),)),
      waves={8: "comb3"}),
    P("Firefly Run", "Arp", "Latched fast 1/32 arp over three octaves of a custom glassy wave, sparkling delay.",
      voice(POLY, poly=8), osc(CUSTOM(5), SINE, oct2=1, fine2=3.0), mix(0.5),
      flt(LP12, 5000.0, 0.15, env=0.2, key=0.6), fenv(0.001, 0.1, 0.2, 0.1),
      amp(0.001, 0.12, 0.2, 0.1), arp(A_UP, 3, "1/32", 0.35, latch=1, tempo=110.0),
      FX_OFF, delay("1/8D", "1/4D", 0.45, 0.25, pingpong=1, lp=7000.0), reverb(0.25, 2.5),
      mods(("rnd", "pan", 0.4)), std_macros(motion=(("o1shape", 0.7),)),
      waves={5: "glass", 6: "bell"}),
    P("Gated Lattice", "Arp", "A stored open chord (root, fifth, 9th) on each key, gated by a synced 1/16 filter-envelope repeat.",
      voice(POLY, poly=16, pan=PAN_SPREAD), osc(SAW, SAW, fine2=10.0), mix(0.5),
      flt(LP24, 300.0, 0.35, env=0.6, key=0.4), fenv(0.001, 0.1, 0.0, 0.08),
      {"fenv.repeat": 1, "fenv.repeatSync": 1, "fenv.repeatDiv": D["1/16"], "chord.on": 1, "tempo.internal": 118.0},
      amp(0.002, 0.3, 0.9, 0.3), FX_OFF, chorus(0.3, 0.5, 0.5, CH_FOUR), delay("1/8D", "1/4", 0.3, 0.15),
      mods(("wheel", "envrate", 0.33)), std_macros(motion=(("envrate", 0.33),)),
      chord=[0, 7, 14]),
    P("Spiral Stair", "Arp", "Mono acid-style arp: up/down over four octaves with legato glide into a resonant, driven LP24.",
      voice(MONO, legato=1, glide=G_LEGATO, glide_time=0.04), osc(SAW, PULSE, pw2=0.5, oct2=-1, fine2=0.0), mix(0.55),
      flt(LP24, 480.0, 0.62, env=0.5, key=0.5, drive=8.0), fenv(0.001, 0.2, 0.1, 0.1),
      amp(0.001, 0.3, 0.8, 0.1), arp(A_UPDOWN, 4, "1/16", 0.85, tempo=126.0), FX_OFF,
      delay("1/8D", "1/4", 0.3, 0.15),
      mods(("vel", "cutoff", 0.2), ("rnd", "cutoff", 0.12)), std_macros()),

    # ---------------------------------------------------------------- FX
    P("Radio Ghost", "FX", "Ring-modulated tones and noise through a narrow band-pass hopping on sample-and-hold.",
      voice(POLY, poly=8), osc(SAW, SINE, semi2=6, fine2=13.0), mix(0.5, ring=0.7, noise=0.15),
      flt(BP, 1200.0, 0.7, sep=0.3, env=0.1, key=0.3, lfo=0.5), fenv(0.01, 0.5, 0.6, 0.6),
      lfo(1, L_SH, 6.0, poly=0), lfo(2, L_SMOOTH, 0.5, poly=0),
      amp(0.02, 0.5, 0.8, 1.2), FX_OFF, delay("1/8D", "1/4", 0.5, 0.3, pingpong=1), reverb(0.35, 4.0),
      mods(("lfo2", "o2pitch", 0.05), ("wheel", "ring", 0.3)), std_macros()),
    P("Storm Engine", "FX", "Pink-noise weather: resonant LP24 driven by a slow repeating envelope and smooth random drift.",
      voice(POLY, poly=4, pan=PAN_SPREAD), osc(SAW, SAW, oct2=-1, fine2=20.0), mix(0.2, noise=0.8, noise_type=PINK),
      flt(LP24, 600.0, 0.6, env=0.4, key=0.1, lfo=0.35), fenv(0.8, 1.6, 0.2, 2.0),
      {"fenv.repeat": 1, "fenv.repeatSync": 0, "fenv.repeatRate": 0.3},
      lfo(1, L_SMOOTH, 0.4, poly=0), amp(1.5, 1.0, 0.9, 3.0), FX_OFF,
      chorus(0.3, 0.8, 0.2, CH_FOUR), reverb(0.45, 7.0, 0.9, 0.05),
      mods(("wheel", "res", 0.3)), std_macros(motion=(("envrate", 0.5),))),
    P("Metal Rain", "FX", "Random 1/32 arp of ring-modulated custom metal partials scattered high and wide.",
      voice(POLY, poly=8), osc(CUSTOM(4), SINE, semi2=7, fine2=17.0), mix(0.5, ring=0.5),
      flt(HP24, 600.0, 0.2, env=0.2, key=0.4), fenv(0.001, 0.1, 0.0, 0.1),
      amp(0.001, 0.12, 0.0, 0.15), arp(A_RANDOM, 3, "1/32", 0.4, tempo=96.0), FX_OFF,
      delay("1/16", "1/8T", 0.5, 0.3, pingpong=1, lp=6500.0), reverb(0.4, 4.0, damping=0.55),
      mods(("rnd", "pan", 0.8), ("rnd", "o2pitch", 0.2)), std_macros(),
      waves={4: "metal", 5: "comb4"}),
    P("Sonar Ping", "FX", "Resonant sine ping that drops in pitch, sent into a long ping-pong delay and a deep space.",
      voice(POLY, poly=6), osc(SINE, TRI, oct2=1, fine2=0.0), mix(0.4),
      flt(BP, 900.0, 0.75, sep=0.8, env=0.3, key=0.7), fenv(0.001, 0.15, 0.0, 0.2),
      {"fenv.toPitch": -5.0}, amp(0.001, 0.6, 0.0, 0.6), FX_OFF,
      delay("1/4D", "1/2", 0.65, 0.35, pingpong=1, lp=3500.0, hp=300.0), reverb(0.4, 6.0, 0.9),
      mods(("vel", "res", 0.1)), std_macros()),
    P("Wind Tunnel", "FX", "White noise in a moving band-pass: LFO 1 sweeps the cutoff, LFO 2 the separation.",
      voice(POLY, poly=4, pan=PAN_SPREAD), osc(SINE, SINE, fine2=0.0), mix(0.5, noise=1.0, noise_type=WHITE),
      flt(BP, 900.0, 0.55, sep=0.6, env=0.0, key=0.2, lfo=0.5),
      lfo(1, L_SINE, 0.11, poly=0), lfo(2, L_TRI, 0.07, poly=0),
      amp(1.2, 1.0, 1.0, 2.5), FX_OFF, chorus(0.3, 0.6, 0.15), reverb(0.35, 5.0, 0.85),
      mods(("lfo2", "sep", 0.5), ("wheel", "res", 0.3)), std_macros(motion=(("sep", 0.6),))),
    P("Orbit Beacon", "FX", "Synced oscillator swept by a slow LFO, ring modulation and a wobbling pitch LFO through a 3-octave-wide band-pass, big echo.",
      voice(POLY, poly=6), osc(PULSE, TRI, pw1=0.5, semi2=12, fine2=0.0, sync=1), mix(0.5, ring=0.3),
      flt(BP, 1300.0, 0.3, sep=3.0, env=0.2, key=0.5), fenv(0.05, 0.8, 0.5, 1.0),
      lfo(1, L_SINE, 0.5, poly=0), lfo(2, L_TRI, 3.0, to_pitch=0.3),
      amp(0.05, 0.5, 0.85, 1.5), FX_OFF, delay("1/4", "1/4D", 0.55, 0.3, pingpong=1), reverb(0.35, 5.0),
      mods(("lfo1", "o2pitch", 0.35), ("wheel", "ring", 0.4)), std_macros(motion=(("o2pitch", 0.25),))),
]


def fmt(v):
    if isinstance(v, int) or float(v).is_integer():
        return str(int(v))
    return repr(float(v))


def write_patch(p, base_params, base_waves, trims):
    params = dict(base_params)
    for k, v in p["params"].items():
        if k not in params:
            sys.exit(f"{p['name']}: unknown parameter id {k}")
        params[k] = v
    params["out.volume"] = max(-60.0, min(6.0, round(p["vol"] + trims.get(p["name"], 0.0), 2)))

    waves = dict(base_waves)
    for slot, recipe in p["waves"].items():
        waves[slot] = WAVES[recipe]
    # Every stored row peaks at exactly 1 at most (the harmonic editor's bar range; the tables are
    # peak-normalised, so scaling a row never changes the sound). Mirrors limitHarmonicPeak() in C++.
    for slot, row in waves.items():
        peak = max(row)
        if peak > 1.0:
            waves[slot] = [1.0 if x == peak else min(1.0, x / peak) for x in row]

    root = ET.Element("RACsoPatch", {"version": "1", "name": p["name"], "category": p["category"], "author": AUTHOR})
    pe = ET.SubElement(root, "Params")
    for k in sorted(params):
        ET.SubElement(pe, "P", {"id": k, "v": fmt(params[k])})
    we = ET.SubElement(root, "Waves")
    for slot in range(1, 9):
        ET.SubElement(we, "W", {"slot": str(slot), "h": " ".join(fmt(x) for x in waves[slot])})
    ET.SubElement(root, "Chord", {"i": " ".join(str(i) for i in p["chord"])})
    ET.indent(root, "  ")
    text = '<?xml version="1.0" encoding="UTF-8"?>\n\n' + ET.tostring(root, encoding="unicode") + "\n"
    (PRESET_DIR / f"{p['name']}.racso").write_text(text, encoding="utf-8", newline="\n")


def update_cmake(files):
    s = CMAKE.read_text(encoding="utf-8")
    body = "\n".join("    " + (f'"{f}"' if " " in f else f) for f in files)
    new, n = re.subn(r"set\(RACSO_FACTORY_PRESETS\n.*?\)", "set(RACSO_FACTORY_PRESETS\n" + body + ")", s, flags=re.S)
    if n != 1:
        sys.exit("could not find the RACSO_FACTORY_PRESETS list in " + str(CMAKE))
    if new != s:
        CMAKE.write_text(new, encoding="utf-8", newline="\n")


def main():
    names = [p["name"] for p in BANK]
    assert len(set(n.lower() for n in names)) == len(names), "duplicate names"
    assert all("oscar" not in n.lower() for n in names)
    order = sorted(BANK, key=lambda p: CATEGORIES.index(p["category"]))  # stable: keeps order within a category
    trims = json.loads(TRIMS.read_text()) if TRIMS.exists() else {}
    base_params, base_waves = base_patch()
    for p in order:
        write_patch(p, base_params, base_waves, trims)
    update_cmake(["Init.racso"] + [p["name"] + ".racso" for p in order])
    counts = {c: sum(1 for p in BANK if p["category"] == c) for c in CATEGORIES}
    print(f"wrote {len(order)} presets: {counts}")


if __name__ == "__main__":
    main()
