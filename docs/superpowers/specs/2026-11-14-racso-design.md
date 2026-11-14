# RACso — Design

Date: 2026-11-14
Status: Draft for approval

## 1. Intent

RACso is a polyphonic software synthesizer, styled after the 1983 OSCar
hardware synth, built as a VST3 plugin and standalone Windows app for the
owner's personal music-making. It should sound musical, feel like a real
instrument, and look professional.

It is an **original implementation**. The sound engine is designed from
publicly documented descriptions of the OSCar hardware's architecture and
from standard, published DSP techniques. It is **not** derived from any
commercial plugin's code, presets, wavetables, artwork or parameter set
(in particular, nothing is taken from GForce impOSCar3). All presets,
waveforms and artwork are created for this project.

## 2. Goals, non-goals, anti-goals

**Goals**
- Full feature set (section 6), one plugin, one window.
- Characterful OSCar-style sound: bright digital-feeling oscillators,
  drawable additive waveforms, a dual filter with "separation", punchy
  envelopes, an arpeggiator and chord memory.
- Professional-looking, resizable vector UI matching the agreed look (section 7).
- Stable and efficient in a DAW: no clicks, zipper noise, aliasing
  artefacts, denormal CPU spikes or crashes; full automation and state recall.
- Ships with an original factory bank of about 40 presets covering basses,
  leads, pads, arps and effects.

**Non-goals**
- Commercial distribution, installers, code signing, copy protection,
  licensing or online features.
- macOS/Linux, AU, AAX, CLAP (the JUCE/CMake setup should not *prevent*
  adding them later, but they are not built or tested).
- Sample-accurate emulation of the hardware's circuitry, or loading
  presets from other products.
- MPE, microtuning and an onboard step sequencer (possible later).

**Anti-goals (a failure even if it technically works)**
- Using any code, presets, wavetables, graphics, logos or trademarks from
  the OSCar hardware or from commercial plugins. The name is RACso; no
  "OSCar" branding appears in the UI.
- Sounding thin or harsh: audible aliasing on high notes, or a filter that
  turns brittle at high resonance.
- A UI that looks like a stock JUCE demo: default sliders, default
  fonts, misaligned controls.

## 3. Constraints

- **Platform:** Windows 11 x64, Visual Studio 2022 (MSVC, C++20).
- **Framework:** JUCE 8 under the free personal ("Starter") licence,
  fetched by CMake (FetchContent, pinned tag). Build with CMake
  presets; formats VST3 and Standalone.
- **Project location:** `C:\dev\reverse\RACso` (git repository).
- **Fonts:** Righteous (SIL Open Font License) for the wordmark, plus one
  OFL UI font (proposal: Varela Round or Inter) for labels, both embedded
  as binary data.
- **Performance target:** 16 notes with unison at 1 and all effects on
  should use less than 15% of one core at 48 kHz with a 256-sample buffer
  on a typical modern desktop CPU.
- **Primary use is the standalone app**, with Akai MPC desktop software
  (VST3 host) second. The standalone app is a first-class product:
  - **Audio/MIDI settings:** device, sample rate, buffer size and MIDI
    input selection, with **ASIO** support for low latency (the Steinberg
    ASIO SDK is fetched at build time; WASAPI and DirectSound also
    available).
  - **Persistence:** the app remembers its audio/MIDI settings, window
    size and last-used patch between launches.
  - **Computer keyboard:** QWERTY keys play the on-screen keyboard, with
    octave up/down keys, so it can be played without a MIDI controller.
    *(Builder's call.)*
- **MPC compatibility:** the editor must also work at a fixed size. Some
  hosts, including MPC, handle resizable plugin windows poorly, so a
  size menu (75–200%) is always available. Program change and state recall must
  work in MPC.
- **Sample rates:** 44.1–192 kHz; any block size including 1 and odd
  sizes; must not allocate or lock on the audio thread.

## 4. Approaches considered

1. **All JUCE: hand-written C++ engine, vector UI drawn in JUCE.** One
   language and toolchain, full control over DSP quality and CPU use, a
   resolution-independent UI. The cost is that a polished UI takes careful
   C++ drawing work. **Chosen.**
2. **JUCE engine plus a WebView (HTML/CSS) UI.** Fastest to style, but means
   two codebases, a parameter bridge with sync and latency bugs, and a
   dependency on the WebView2 runtime. Rejected.
3. **Faust DSP compiled into JUCE.** Quick for filters and effects, but a poor
   fit for additive waveform drawing, voice allocation, the arpeggiator and
   chord memory, which would end up in C++ anyway. Rejected.

## 5. Architecture

```
RACso/
  CMakeLists.txt, CMakePresets.json
  assets/        fonts, presets (*.racso XML), optional SVG icons
  src/
    plugin/      PluginProcessor, PluginEditor, parameter layout, state, presets
    dsp/         engine (voice manager, voice), oscillators, wavetable builder,
                 filters, envelopes, LFOs, modulation, arp/chord, effects
    ui/          LookAndFeel, panel sections, custom knob/switch/display widgets,
                 harmonic editor, patch browser
  tests/         Catch2 unit tests for DSP and state (built as a console exe)
```

- **Threading:** the audio thread runs the engine; the message thread runs
  the UI. Parameters use `AudioProcessorValueTreeState` (APVTS) and the
  engine reads atomics once per block, then smooths them. Waveform edits
  are rebuilt on a background thread and swapped in lock-free (double
  buffer plus atomic pointer).
- **Processing:** the engine renders in sub-blocks of up to 32 samples.
  Modulation sources are evaluated at sub-block rate; audio-rate paths
  (oscillators, filter, amp) are per sample. MIDI events split sub-blocks
  so note timing is sample-accurate.
- **Oversampling:** the voice's oscillator, filter and drive stage runs at
  2× the host rate (up to 96 kHz base; 1× at or above 96 kHz). A half-band
  polyphase decimator brings it back down before the effects.

## 6. Sound engine — feature specification

### 6.1 Voices
- Polyphony: 1–16 notes, selectable. Play modes: **Poly**, **Mono**
  (last-note priority, legato option) and **Duo**.
- **Duo** (hardware-style): a single voice in which Osc 1 plays the lowest
  held note and Osc 2 the highest, sharing one filter and one set of
  envelopes. With only one key held, both oscillators play that note,
  keeping Osc 2's octave, semitone and detune offsets. Each oscillator
  glides separately. The envelopes retrigger when a new note is added
  unless legato is on. Hard sync still applies when switched on.
  *(Builder's call, following the original hardware's duophonic behaviour.)*
- **Unison** is a separate switch that works in every play mode. Each note
  stacks 1–8 voices, with detune and stereo-spread controls. The engine
  has a fixed pool of **32 voices**. Polyphony limits how many notes play
  at once, and unison voices come out of the pool. If notes × unison is
  more than 32, the notes still sound but each gets fewer unison voices.
  *(Builder's call.)*
- Voice stealing works per note, not per voice: release the oldest released
  note first, then the quietest. Every voice of a stolen note gets a
  2–5 ms fade-out, never a hard cut.
- Glide: off / always / legato-only; time 0–5 s; constant-time or
  constant-rate; optional per-voice glide spread for unison.
- Pitch bend range up and down separately (0–24 semitones). Global master
  octave −2…+2. Tuning reference fixed at 440 Hz.

### 6.2 Oscillators (×2)
- Each oscillator selects **Sawtooth, Pulse, Triangle, Sine, or Custom
  1–8**.
- Pulse has a pulse-width control (5–95%) that can be modulated.
- **Custom waves** are additive: 32 harmonic levels (0–1 each) drawn in
  the harmonic editor. Each patch stores its own 8 custom waves.
  Built-in presets in the editor (saw-like, square-like, organ, bell,
  hollow, etc.) are original drawings.
- **Wavetable morph:** the oscillator's "Shape" control morphs between the
  selected wave and the next custom wave slot, smoothly. Modulatable.
- **Anti-aliasing:** all waves (including the basic shapes) are stored as
  band-limited mipmap tables, one per octave, each containing only the
  harmonics below Nyquist at the oversampled rate. Linear interpolation
  within a table, crossfade between adjacent mip levels.
- Osc 2: octave (−2…+2), semitone (−12…+12) and fine detune (±100 cents).
  Hard sync of Osc 2 to Osc 1 is switchable.
- **Ring modulation** of Osc 1 × Osc 2, with its own level in the mixer.
- **Noise:** white or pink, with its own level.
- Mixer: Osc 1 / Osc 2 balance, ring level, noise level.

### 6.3 Dual filter ("separation")
- Two 12 dB/octave zero-delay-feedback (TPT) state-variable filters in
  series. Their cutoffs are offset from the main cutoff by **Separation**
  (±3 octaves). Together they give these modes:
  **Low-pass 24, High-pass 24, Band-pass (LP→HP, width set by Separation),
  Notch (parallel LP+HP), Low-pass 12** (single filter).
- Controls: Cutoff, Resonance (self-oscillates at max, stays musical),
  Separation, Drive (tanh-style soft saturation before the filter,
  0–+24 dB with auto gain compensation), Keyboard tracking (0–100%),
  Envelope amount (bipolar), LFO amount.
- Cutoff and separation are smoothed per sample at the oversampled rate.

### 6.4 Envelopes
- **Filter envelope** and **Amp envelope**: ADSR plus a Delay stage on the
  filter envelope. Times 0.5 ms–20 s, exponential curves.
- **Envelope repeat:** the filter envelope can loop (re-trigger at the end
  of decay) at a rate set by an envelope repeat control, or synced to tempo.
- Velocity can scale envelope amount, attack time and release time
  (sensitivity controls).
- **Mod envelope:** a third, simple AD/AR envelope assignable in the
  modulation matrix.

### 6.5 LFOs (×2)
- Waves: sine, triangle, saw up, saw down, square, sample & hold, smooth
  random.
- Rate 0.02–50 Hz free, or tempo-synced (1/32 to 8 bars, dotted and
  triplet values).
- Fade-in time; retrigger per note or free-running; mono (global) or
  poly (per voice).

### 6.6 Modulation matrix
- 8 slots: source → destination with a bipolar amount.
- **Sources:** LFO 1, LFO 2, filter envelope, amp envelope, mod envelope,
  velocity, keyboard pitch, mod wheel, aftertouch (channel), expression
  (CC 11), pitch bend, macros 1–4, random-per-note.
- **Destinations:** osc 1/2 pitch, osc 1/2 shape, osc 1/2 pulse width,
  osc mix, ring level, noise level, cutoff, resonance, separation, drive,
  amp level, pan, LFO 1/2 rate, envelope repeat rate, effects sends/mixes.
- The fixed routings on the panel (filter envelope amount, LFO-to-pitch,
  etc.) still exist; the matrix adds to them.

### 6.7 Arpeggiator and chord memory
- **Arpeggiator:** up, down, up/down, order played, random; range of
  1–4 octaves; rate free or tempo-synced; gate length; latch (hold);
  swing. Syncs to host transport when the host is playing; uses an
  internal tempo control in standalone mode.
- **Chord memory:** play a chord while holding "learn" to store it; each
  incoming note then plays the stored chord transposed. The chord is
  saved with the patch. Can feed the arpeggiator.

### 6.8 Effects (stereo, fixed order: chorus → delay → reverb)
- **Chorus:** 2-voice/4-voice modes, rate, depth, mix. Bypassable.
- **Delay:** stereo with independent left/right time (free or synced),
  feedback, ping-pong option, low-pass and high-pass in the feedback path,
  ducking (delay level drops while you play), mix. Bypassable.
- **Reverb:** algorithmic (FDN, 8 delay lines with modulation): size,
  decay, pre-delay, damping, modulation, mix. Bypassable.
- **Output:** master volume, stereo voice pan mode (centre, alternate
  per voice, random spread).

### 6.9 Macros
- 4 macro knobs. Each macro can drive up to 4 destinations with their
  own bipolar amounts (set in a small macro assignment panel).
- Macros work as **modulation offsets**, like matrix slots: the target
  knobs don't move. The panel shows a modulation ring around a target
  knob. Destinations are the continuous destinations in the 6.6 list;
  stepped controls such as waveform, filter mode or bypass can't be
  targeted. Macros are host-automatable parameters and are also
  matrix sources. *(Builder's call.)*

### 6.10 MIDI
- Note on/off with velocity, sustain pedal (CC 64), mod wheel (CC 1),
  expression (CC 11), channel aftertouch, pitch bend, program change.
- **Program change** selects from a single fixed list: factory presets in
  their shipped order (0…N−1), then user presets in alphabetical order.
  Program numbers above the list length are ignored. Bank select
  (CC 0/32) is ignored. Presets are not exposed as a host/VST3 program
  list; the plugin reports a single program. *(Builder's call.)*
- **MIDI learn:** right-click any control → "Learn MIDI CC"; mappings are
  global (saved in the user settings file, not per patch).

## 7. User interface

### 7.1 Look (agreed)
- Matte black face between dark moulded end panels.
- Each section has a coloured accent strip along its top edge and on its
  label: **Oscillators blue, Filter yellow, Envelopes orange-red,
  LFO/Arp green, Effects purple** (Mixer/Voice/Mod/Macros use neutral or
  derived colours; builder's call, keep it cohesive).
- **Silver knobs with a coloured pointer** matching their section.
- "RACso" wordmark in **Righteous**, top left.
- A green LCD-style display at the top shows patch name, and the name and
  value of the control being touched.
- An on-screen keyboard runs along the bottom, with pitch bend and mod
  wheel to its left.

### 7.2 Layout
```
┌▓┬──────────────────────────────────────────────────────────────┬▓┐
│▓│ RACso          [ P01  INIT PATCH      ]   ◄ ►  SAVE  MENU    │▓│
│▓│ ─OSC 1──── ─OSC 2──── ─MIX── ─FILTER──────── ─ENVELOPES───── │▓│
│▓│ ◎ ◎ ◎      ◎ ◎ ◎ ◎    ◎ ◎ ◎  ◎ ◎ ◎ ◎ ◎       ◎◎◎◎ ◎◎◎◎ ◎     │▓│
│▓│ [wave]     [wave]     ring   type sep drive  filter  amp rpt │▓│
│▓│ ─LFO 1/2── ─ARP / CHORD─── ─VOICE/GLIDE─ ─MOD MATRIX─ ─FX─── │▓│
│▓│ ◎ ◎ ◎ ◎    ◎ ◎ ◎ [mode]    ◎ ◎ [uni]     [src→dst]   ◎◎◎◎◎◎  │▓│
│▓│ ─MACROS── ◎ ◎ ◎ ◎                                            │▓│
│▓│ ║║ ▌█▌█▌▐█▌█▌█▌▐█▌█▌▐█▌█▌█▌▐█▌█▌▐█▌█▌█▌▐█▌█▌▐█▌█▌█▌▐█▌        │▓│
└▓┴──────────────────────────────────────────────────────────────┴▓┘
```
- Signal flow runs left to right across two rows.
- The window is resizable with a fixed aspect ratio, from about 1200×700
  up to 4K, plus a few preset sizes (75/100/125/150/200%). Everything is
  drawn as vectors.
- **Mod matrix** and **macro assignment** show as a compact summary on the
  panel; clicking opens a pop-over panel to edit all slots.
- **Harmonic editor:** clicking an oscillator's wave display opens a
  pop-over with 32 vertical harmonic bars (draw with the mouse), a live
  waveform preview, the 8 custom-wave slots, preset shapes, and
  copy/paste/clear.
- **Patch browser:** clicking the display opens a list overlay with
  categories (Bass, Lead, Pad, Keys, Arp, FX, User), search, and
  save/save-as/rename/delete for user patches.
- **Controls:** drag vertically to change a knob, Shift-drag for fine
  adjustment, double-click to reset, and right-click for a menu (reset,
  MIDI learn, copy value). Mouse wheel adjusts. A hover tooltip and the
  LCD show the value.

## 8. Presets and state

- **Patch file:** XML, extension `.racso`, containing a format version,
  patch name, category, author, all parameter values by stable ID, the
  8 custom waves, the chord memory, and macro assignments. Loader
  ignores unknown parameters and uses defaults for missing ones, so
  later versions stay compatible.
- **Locations:** factory presets are embedded in the binary. User presets
  live in `Documents\RACso\Presets\`, and global settings (MIDI learn
  map, UI size, standalone audio settings) in
  `%APPDATA%\RACso\settings.xml`.
- **DAW state:** `getStateInformation` writes the same XML as a patch
  file plus the current preset name; loading restores everything.
- **Parameter IDs** are stable, human-readable strings defined in one
  table; they are never renamed after the first release build (add new
  ones instead) so saved projects keep working.

## 9. Quality and testing

- **Unit tests (Catch2):** wavetable band-limiting (no energy above
  Nyquist for each mip level); filter stability at extreme cutoff,
  resonance and sample rates; envelope timing accuracy; voice allocation
  and stealing; arpeggiator note order and timing; chord memory; patch
  save/load round-trip; state round-trip.
- **Offline render checks:** a test tool renders reference notes and
  sweeps to WAV for listening and to catch NaN, Inf, denormals, DC offset
  or clipping.
- **Host checks:** pluginval (strictness level 5 or higher) passes.
  **Acceptance in Akai MPC desktop software (Windows, VST3):** the plugin
  is discovered, plays from MIDI, its parameters automate, and a saved
  MPC project reopens with the identical sound and patch name. The
  window sizes correctly at every size-menu setting.
- **Standalone acceptance:** runs on ASIO and WASAPI. Audio/MIDI settings,
  window size and last patch survive a restart. Switching audio devices
  while playing doesn't crash. QWERTY playing works.
- **Performance check:** a benchmark renders the worst-case patch
  (16 voices, effects on) and reports real-time CPU use against the
  target in section 3.

## 10. Left to the builder

- Exact DSP algorithm details within the stated techniques (filter
  saturation curve, chorus delay ranges, FDN matrix, smoothing times),
  tuned for musicality.
- Exact knob ranges, defaults and skew curves; parameter display formats.
- Precise pixel layout within the agreed structure and colours; neutral
  section colours; knob art details; UI font choice among OFL fonts.
- Internal class names and file breakdown.
- The factory preset sounds themselves (about 40, original).
- Build order and milestones (the plan will define them, but each
  milestone should leave a playable build).
