# RACso

RACso is a polyphonic software synthesizer for Windows, styled after the
1983 OSCar hardware synth. It ships as a VST3 plugin and a standalone app,
built with JUCE 8 and C++20.

It is an **original implementation**: the sound engine is designed from
publicly documented descriptions of the OSCar hardware's architecture and
from standard, published DSP techniques. It is not derived from any
commercial plugin's code, presets, wavetables or artwork. All presets,
waveforms and UI artwork are created for this project, and no "OSCar"
branding appears anywhere in it.

<img width="1495" height="902" alt="image" src="https://github.com/user-attachments/assets/94801740-a0d8-4d89-a1da-48289f33df8d" />


## Features

- **Voices** — 1–16 note polyphony with Poly, Mono and hardware-style Duo
  play modes, plus a separate unison switch (1–8 voices per note, detune
  and stereo spread) backed by a 32-voice pool. Per-note voice stealing
  with a short fade, glide (off/always/legato, constant-time or
  constant-rate), and separate up/down pitch bend range.
- **Oscillators (×2)** — Sawtooth, Pulse (modulatable pulse width),
  Triangle, Sine, or 8 custom additive waves per patch, drawn as 32
  harmonic levels in a harmonic editor. Wavetable morph ("Shape") between
  waves, modulatable. All waves are band-limited/mipmapped per octave to
  avoid aliasing.
- **Dual filter** with a "separation" control, punchy envelopes, two LFOs,
  a modulation matrix, an arpeggiator and chord memory.
- **Effects** — chorus, stereo delay and an FDN reverb.
- **Vector UI** — a resizable, professional-looking custom-drawn interface
  (no stock JUCE widgets), with a size menu (75–200%) for hosts that
  don't handle resizable plugin windows well, such as the Akai MPC.
- **Standalone app** — first-class target with audio/MIDI device
  selection (including ASIO), persisted settings/window size/last patch,
  and QWERTY-keyboard play.
- Full parameter automation and state recall, 44.1–192 kHz sample rates,
  any block size, no allocation or locking on the audio thread.

See `docs/superpowers/specs/2026-11-14-racso-design.md` for the full design
spec.

## Building

Requires Windows 11 x64, Visual Studio 2022 (MSVC, C++20) and CMake 3.25+.
Dependencies (JUCE 8.0.4, Catch2 v3.7.1) are fetched automatically via
CMake `FetchContent`.

```sh
cmake --preset vs2022
cmake --build build --config Release
```

This builds the `VST3` and `Standalone` plugin formats, plus the test suite.

### Optional SDKs

Two third-party SDKs are not redistributed with this repository and are
auto-detected at configure time if present under `third_party/`:

- **ASIO** (`cmake/Asio.cmake`) — for low-latency audio in the standalone
  app.
- **VST2** (`cmake/Vst2.cmake`) — Steinberg withdrew the VST2 SDK license
  in 2018, so building the legacy `VST` format requires supplying your own
  copy of the VST2.4 SDK at `third_party/VST2_SDK`.

Without these, RACso still builds fine as VST3 and Standalone.

## Testing

```sh
ctest --test-dir build -C Release
```

Unit tests (Catch2) cover the DSP engine, voice management, modulation,
presets, the UI and the standalone app.
