# Standalone acceptance (Task 17, spec section 9)

Standalone = `RACso_Standalone` (custom JUCEApplication, `src/plugin/StandaloneApp.cpp`).
Settings: audio device / MIDI inputs / window in `%APPDATA%\RACso\standalone.settings`;
patch and UI settings in `%APPDATA%\RACso\settings.xml` (`lastPatch`, `uiScale`, `midiLearn`).

## Verified automatically

- [x] ASIO SDK detected at `third_party/ASIOSDK` (`common/iasiodrv.h`): CMake prints
      `ASIO SDK found: ... (building with ASIO, JUCE_ASIO=1)`; `JUCE_ASIO=1` is defined for
      `racso_juce`, the plugin shared code, the Standalone, the VST3 and the tests. The SDK is git-ignored
      (`third_party/`) and not committed.
- [x] Debug and Release build of VST3 and Standalone with ASIO enabled, no warnings.
- [x] `[qwerty]` tests: A plays note 60; X then A plays 72; focus loss releases every held QWERTY note;
      full key map A W S E D F T G Y H U J K O L P ; = notes 60..76; Z / X octave within C1..C7; C / V velocity
      40 / 64 / 100 / 127; key repeat ignored; a held note is released on the pitch it started.
- [x] `[standalone]` tests: `lastPatch` is written to settings on every preset load;
      `restoreLastPatch()` loads it by name and falls back to Init; MENU has no "Audio/MIDI Settings..." outside
      the standalone app.
- [x] Full `ctest` passes (see the task report for the counts).
- [x] The Standalone launches (default audio device) and stays up; the audio device state is written to
      `%APPDATA%\RACso\standalone.settings` on quit (see the task report for the launch evidence).
- [x] No audio input is configured (0 in / 2 out), so JUCE's "audio input is muted" banner and mute
      switch do not appear.

## Manual checks (need a human with audio hardware)

Use an ASIO device (e.g. the interface's ASIO driver, or ASIO4ALL) for the first pass and WASAPI for the
second.

- [ ] MENU (header) > "Audio/MIDI Settings..." opens the device dialog; the VST3 build's MENU has no such item.
- [ ] ASIO: pick an ASIO device, sample rate and buffer size; sound plays with no dropouts at 256 and 128 samples.
- [ ] WASAPI: same with a WASAPI (shared / exclusive) device.
- [ ] Play from a MIDI keyboard: notes, pitch bend, mod wheel, sustain. On the very first run (delete
      `%APPDATA%\RACso\standalone.settings` first) every connected MIDI input is already enabled in the dialog;
      after that the saved selection is restored as the user left it.
- [ ] Play from the computer keyboard: A W S E D F T G Y H U J K O L P ; = C4..E5; Z / X move the octave
      (shown top right of the KEYBOARD strip as "QWERTY C3" etc.); C / V change velocity; holding a key does
      not retrigger; the keys work right after launch and after closing the dialog / an overlay without clicking.
- [ ] Alt-tab away while a QWERTY note is held: the note is released (no stuck note).
- [ ] Change the audio device (and sample rate / buffer size) while a note is held: no crash, no stuck or
      hanging note, sound resumes on the new device.
- [ ] Quit and relaunch: the audio device, sample rate and buffer size, the enabled MIDI input(s), the window
      position and size, and the sound (last patch, including unsaved knob edits) are all restored.
- [ ] Load a different factory / user patch, quit and relaunch: that patch is the one that comes back.
- [ ] MENU > UI Size, then resize by dragging a corner, quit and relaunch: the window size is restored.

Results / notes:

