# Host acceptance: MPC and REAPER (Task 19, owner-run)

This checklist needs a human with the hosts and audio hardware. Tick each box and note pass/fail.
Automated host-conformance evidence (pluginval levels 5 and 8) is in `pluginval.md`.

## 0. Install (do this first)

Copy the folder
`C:\dev\reverse\RACso\build\src\plugin\RACso_artefacts\Release\VST3\RACso.vst3`
into `C:\Program Files\Common Files\VST3\` (Explorer, which asks for admin, or an elevated PowerShell):

```powershell
Copy-Item -Recurse -Force 'C:\dev\reverse\RACso\build\src\plugin\RACso_artefacts\Release\VST3\RACso.vst3' 'C:\Program Files\Common Files\VST3\'
```

Then rescan plug-ins in the host. To pick up a rebuilt version, close the host first (it locks the DLL) and
copy again. Rebuild with `cmake --build build --config Release` if the folder is missing or stale.

Reference facts for the checks below:

- Plug-in name `RACso`, vendor `RACso Audio`, instrument (synth), stereo out, no audio input.
- Size menu: header MENU > "UI Size" > 75% / 100% / 125% / 150% / 200% (window = 1200x700 at 100%).
- Program change n loads preset n (factory presets in shipped order, then user presets alphabetically); numbers
  past the list are ignored; bank select (CC 0/32) is ignored. The plug-in reports a single host program, so
  hosts will not show a preset list; use MIDI program change events.
- The patch name is shown in the header LCD.
- **Program changes in sequences:** put MIDI program changes slightly ahead of notes in a sequence; a program
  change on the same tick as a note may cut that note, and offline renders may apply program changes late
  (the preset loads on the message thread, after the block that carried the program change).

## 1. MPC (desktop software)

Host / version: ____________________   Date: ____________

- [ ] **Discovered.** After a plug-in rescan, "RACso" (RACso Audio) is listed as an instrument and loads on a
      track without an error or crash. Pass / Fail: ______
- [ ] **Plays from pads / MIDI.** Notes from the pads, a keyboard or a MIDI track sound, with sensible velocity
      response; note-off releases (no stuck notes); pitch bend and mod wheel work if the controller has them.
      Pass / Fail: ______
- [ ] **Cutoff automation.** Record or draw automation of the Filter Cutoff parameter in a sequence; on playback
      the filter audibly sweeps and the knob moves on the plug-in UI. Pass / Fail: ______
- [ ] **Program change.** Send MIDI program change 0, 1, 2 ... from the MPC sequence: each selects the
      corresponding preset (patch name in the LCD changes and the sound changes). A number beyond the preset
      count leaves the patch unchanged. Pass / Fail: ______
- [ ] **Program change timing.** In a sequence put a program change one tick (or a 1/64) ahead of a note: the
      note plays with the new preset. Then move the program change onto the same tick as the note and note what
      happens (the note may be cut; this is the documented limitation, not a failure).
      Ahead: Pass / Fail: ______  Same tick: ______
- [ ] **Bypass mid-chord.** Hold a chord, bypass the plug-in (track insert bypass), release the chord while
      bypassed, then un-bypass: no note is left sounding or stuck, and there is no click or burst of the old
      tail on un-bypass; the next notes play normally. Pass / Fail: ______
- [ ] **Size menu.** For each of 75%, 100%, 125%, 150%, 200%: the plug-in window resizes and the whole panel
      fits without clipping or scrollbars (MPC may limit the window on a small screen; note any value that
      does not fit). 75% __  100% __  125% __  150% __  200% __
- [ ] **Save / reopen.** Choose a distinctive preset and tweak a few knobs (cutoff, an envelope, an FX amount),
      play a note and remember the sound. Save the MPC project, close MPC completely, reopen the project:
      the same patch name shows in the LCD, the knobs are where you left them, and the sound is identical.
      Pass / Fail: ______
- [ ] **No problems on close.** Removing the track, closing the project and quitting MPC do not hang or
      crash. Pass / Fail: ______

Notes / issues: ______________________________________________

## 2. REAPER

Host / version: ____________________   Date: ____________

Same checks as MPC. In REAPER: Options > Preferences > Plug-ins > VST > Re-scan (or "Clear cache and re-scan"),
then add RACso from the FX browser (instruments; it appears as "VST3i: RACso (RACso Audio)").

- [ ] **Discovered.** RACso is listed after the re-scan and loads without error. Pass / Fail: ______
- [ ] **Plays from MIDI.** Play from the virtual keyboard (Alt+B) or an armed MIDI input; notes sound,
      note-off releases, sustain (CC 64), mod wheel (CC 1) and pitch bend respond. Pass / Fail: ______
- [ ] **Cutoff automation.** In the FX window use Param > "Show track envelope" (or the Write/Latch automation
      mode while turning the knob) on Filter Cutoff; playback sweeps the filter and the knob follows.
      Pass / Fail: ______
- [ ] **Program change.** Insert MIDI program change events (MIDI editor: Insert > Program change) on the
      item: each selects the matching preset and the LCD patch name follows; an out-of-range number is
      ignored. Pass / Fail: ______
- [ ] **Program change timing.** Place a program change slightly ahead of a note (e.g. 1/64 earlier): the note
      plays with the new preset, both in playback and in File > Render. Then put it on the same position as the
      note and note the result (the note may be cut; offline renders may apply the change late; documented).
      Ahead: Pass / Fail: ______  Same position: ______
- [ ] **Size menu.** MENU > UI Size at 75% / 100% / 125% / 150% / 200%: the REAPER FX window follows and the
      panel fits. 75% __  100% __  125% __  150% __  200% __
- [ ] **Save / reopen.** Save the project (.rpp), close REAPER, reopen: same patch name, same knob positions,
      identical sound. Optionally render the project twice (File > Render) and confirm the files match.
      Pass / Fail: ______
- [ ] **Bypass / offline.** Toggling FX bypass and "FX offline" mid-note does not crash or leave a stuck
      note. Pass / Fail: ______
- [ ] **Bypass mid-chord.** Hold a chord (virtual keyboard or a MIDI item), bypass the FX, release the chord
      while bypassed, then un-bypass: nothing is left sounding or stuck, no click or old reverb/delay tail
      bursts back, and new notes play normally. Pass / Fail: ______

Notes / issues: ______________________________________________

## 3. Reporting

For any failure record: host and version, the step, and what happened (plus `%APPDATA%\RACso\settings.xml` if
relevant). Fix it in the owning task's area and re-run the affected items.
