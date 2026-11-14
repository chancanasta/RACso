# pluginval results (Task 19)

Plug-in under test: RACso v0.1.0 (VST3, Release build, MSVC, x64)
`build/src/plugin/RACso_artefacts/Release/VST3/RACso.vst3`

Validator: pluginval 1.0.4 (JUCE v8.0.3), the Windows zip from Tracktion's official GitHub releases
(`https://github.com/Tracktion/pluginval/releases/latest`, tag v1.0.4). The binary lives in `build/pluginval/`
(git-ignored) and is not committed. Run on 2026-11-14, Windows 11 x64.

## Command lines

```
# required gate
pluginval.exe --strictness-level 5 --validate-in-process --output-dir build/pluginval ^
    "build/src/plugin/RACso_artefacts/Release/VST3/RACso.vst3"

# informational, stricter
pluginval.exe --strictness-level 8 --validate-in-process --output-dir build/pluginval "<same path>"

# extra: wider sample-rate / block-size matrix at level 5 (includes 192 kHz and block sizes 1, 7, 333)
pluginval.exe --strictness-level 5 --validate-in-process --sample-rates 44100,48000,88200,96000,192000 ^
    --block-sizes 1,7,64,333,1024 --output-dir build/pluginval "<same path>"
```

## Summary

| Run | Strictness | Result | Wall time | Warnings / errors in log |
|---|---|---|---|---|
| Required | 5 | **SUCCESS** (exit 0) | 5.4 s | none |
| Informational | 8 | **SUCCESS** (exit 0) | 16.7 s | none |
| Extra matrix (44.1-192 kHz, blocks 1/7/64/333/1024) | 5 | **SUCCESS** (exit 0) | not timed | none |

No failures at any level, so no code changes were needed.

### Test groups at strictness 5 (19 groups, all completed with no failure)

Scan, Open plugin (cold), Open plugin (warm), Plugin info, Plugin programs, Editor, Open editor whilst processing,
Audio processing, Plugin state, Automation (15 sample-rate x block-size combinations: 44.1 / 48 / 96 kHz x
64..1024), Editor Automation, Automatable Parameters, auval, vst3 validator, Basic bus, Listing available buses
(0 in / 2 out, stereo output), Enabling all buses, Disabling non-main busses, Restoring default layout.

### Additional groups at strictness 8 (25 groups in total, all passed)

Non-releasing audio processing, Plugin state restoration, Parameters, Background thread state,
Parameter thread safety, Fuzz parameters.

## Notes

- "auval" is a no-op on Windows (macOS-only) and "vst3 validator" is skipped because no Steinberg
  `validator.exe` path was given (`--vst3validator`); neither is a failure. JUCE's own VST3 helper generates
  `moduleinfo.json` at build time (visible in the build log).
- The per-run text reports written by `--output-dir` are in `build/pluginval/` (git-ignored); the full console
  logs were captured as `l5.txt`, `l8.txt` and `l5x.txt` in the same folder.
- Reproduce: build Release (`cmake --build build --config Release`), then run the commands above.
