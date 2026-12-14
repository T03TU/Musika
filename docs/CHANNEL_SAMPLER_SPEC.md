# Channel Sampler Specification (SMP / INS / MISC)

Musika's Channel Sampler implements a two-stage sample processing architecture—separating zero-runtime-CPU offline cached buffer transforms (**Stage A**) from per-callback real-time polyphonic voice synthesis (**Stage B**)—wrapped in a 3-tab floating **Channel Sampler** window (`src/ui/ChannelSamplerEditor.h/.cpp`).

## Two-Stage Buffer Architecture

### Stage A — Offline Precomputed Cache (`src/engine/SamplerCache.cpp`)

`rebuildPrecomputedCache()` runs on the UI/worker thread whenever precomputed parameters, sample rate, or offline stretch settings change, producing a derived `std::shared_ptr<const Sample>` (`SamplerChannel::cachedSample`). When **Keep on disk** (`SamplerSettings::keepOnDisk`) is enabled or all offline parameters are at identity, Stage A is bypassed and `Sequencer` reads the raw buffer directly.

Stage A transforms execute in canonical order:

1. **Load Resample (`autoResample`)**: 4-point cubic Hermite sample-rate conversion when source rate differs from project/export rate.
2. **Boundary Trim (`smpStart`, `smpLength`)**: Slices `[smpStart, smpLength]` frames (clamped to `>= 1` frame) and remaps embedded cue markers.
3. **Silence Gate (`trimThreshold`)**: Strips trailing samples below `trimThreshold * 0.25` (retaining at least 16 frames).
4. **DC Offset (`removeDcOffset`)**: Subtracts per-channel arithmetic mean.
5. **Polarity (`reversePolarity`)**: Multiplies samples by `-1.0f`.
6. **Stereo Promotion & Swap (`swapStereo`)**: Promotes mono buffers to stereo when `fadeStereo` or `stereoDelay` is active, then swaps `L ↔ R`.
7. **Reverse (`reverse`)**: Reverses sample order in place (`x[N - 1 - n]`).
8. **Fade Stereo (`fadeStereo`)**: Applies a linear cross-channel pan ramp from Left to Right across duration.
9. **Legacy Valve DSP (`PrecomputedValve`)**:
   - `boost` (`1.0 + 3.0 * boost`) + optional hard `0 dBFS` `clip`.
   - `eqTilt`: 1-pole bipolar tilt balance around `1 kHz`.
   - `rmMix` / `rmFreq`: Sine ring modulator (`20 Hz – 5 kHz`).
   - `cut` / `res`: 2-pole resonant TPT State-Variable low-pass filter.
   - `reverbMix` / `reverbHall`: 4-comb Schroeder room/hall reverb.
   - `stereoDelay`: Haas L/R micro-delay up to `±20 ms`.
   - `pogo`: Exponential pitch-drop resampling envelope (`60 ms` decay constant).
10. **Fades & Crossfade (`fadeIn`, `fadeOut`, `crossfade`)**: Cosine S-curve fade-in/out ramps and equal-power tail-over-head loop crossfading.
11. **Normalize (`normalize`)**: Scales peak magnitude to `1.0f` (`0.0 dBFS`), guarded against silent buffers (`peak < 1e-7f`).
12. **Clean-Room Offline Time Stretching (`src/engine/SamplerStretch.cpp`)**:
    - `e3Generic` / `e3Mono`: WSOLA cross-correlation overlap-add time-stretcher + cubic Hermite pitch decoupling.
    - `sliceStretch` / `sliceMap`: Cue-marker / transient-onset beat slicing across `stretchMul`, `stretchTimeBeats`, and `stretchPitchCents`.

### Stage B — Real-Time Polyphonic Voice Engine (`src/engine/Sequencer.cpp`)

All Stage B operations execute on the audio thread with zero locks and zero heap allocations:

- **Interpolation & Pitch**: 4-point cubic Hermite interpolation (`hermiteReadSample`), root-note offset (`misc.rootNote`), master `pitchKnob * pitchRangeSemitones` (`1–48` semitones), and `stretchPitchCents` / `stretchMul` / `stretchTimeBeats` in `Resample` mode.
- **Playhead & Looping**: Automatable `startOffset` and waveform click-to-audition (`LiveMidi::previewAt`) advance the initial frame without mutating `cachedSample`. `useLoopPoints` loops `[loopStart, loopEnd]`, with `pingPongLoop` reversing playhead direction at boundaries.
- **Declicking Modes (`DeclickMode`)**: Cosine S-curve micro-fades (`0.5 * (1 - cos(pi * t))`) at sample boundaries:
  - `Out only (no bleeding)`: `0 ms` in / `10 ms` out (active when sample boundaries are trimmed or offset via `SMP START`, `LENGTH`, or `START OFFSET`, leaving unmodified raw samples transparent)
  - `Transient (no bleeding)`: `1.5 ms` in / `10 ms` out
  - `Transient (bleeding)`: `1.5 ms` in / `20 ms` out
  - `Generic (bleeding)`: `20 ms` in / `20 ms` out
  - `Smooth (bleeding)`: `100 ms` in / `100 ms` out
  - `Crossfade (bleeding)`: `200 ms` in / `200 ms` out
- **INS Articulators**: 5 independent `DAHDSR` envelopes + tempo-synced sine LFOs (`Pan`, `Volume`, `Mod X`, `Mod Y`, `Pitch`) and a 2-channel TPT State-Variable Filter (`Low Pass`, `Band Pass`, `High Pass`). Bypassed at zero CPU cost when inactive.
- **MISC Voice Allocation**: `cutGroup` / `cutByGroup` (`1–64`) cross-channel `5 ms` anti-click voice choking, `maxPolyphony` oldest-voice stealing, and `portamento` / `slideTimeMs`.
- **Output Bus**: Optional `-3 dB` circular panning law (`circularPan`) and `MixSettings::gain` / `muted` routed to the channel's assigned Mixer bus (`destination`).

## Persistence & Offline Export

- **JSON Schema v10 (`src/storage/ProjectSerializer.cpp`)**: Channels persist non-default `SamplerSettings` under `"sampler"`. Projects whose channels use default `SamplerSettings` continue writing `schemaVersion <= 9`.
- **WAV Metadata**: `decodeSample()` extracts bit depth (`bitsPerSample`), embedded `cue ` slice offsets, and `smpl` loop points (`Loop0Start`, `Loop0End`).
- **WAV Export (`src/storage/WavExport.cpp`)**: Rebuilds `cachedSample` at the target export sample rate (`44.1 kHz` or `48 kHz`) before offline rendering.
