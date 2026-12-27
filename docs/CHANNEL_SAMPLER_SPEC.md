# Channel Sampler Specification (SMP / INS / MISC)

Musika's Channel Sampler implements a two-stage sample processing architecture—separating zero-runtime-CPU offline cached buffer transforms (**Stage A**) from per-callback real-time polyphonic voice synthesis (**Stage B**)—wrapped in a 3-tab floating **Channel Sampler** window (`src/ui/ChannelSamplerEditor.h/.cpp`).

## Two-Stage Buffer Architecture

### Stage A — Offline Precomputed Cache (`src/engine/SamplerCache.cpp`)

`rebuildPrecomputedCache()` runs with cooperative `std::stop_token` support whenever precomputed parameters, sample rate, or offline stretch settings change, producing a derived `std::shared_ptr<const Sample>` (`SamplerChannel::cachedSample`). Short or cleared buffers (`<= 262,144` samples without offline stretching) run synchronously for instant feedback, while heavy jobs dispatch to a cancellable `std::jthread` worker (`samplerCacheWorker`) with generation-counter discard, responsive 60 FPS slider drags, a `"Processing audio..."` overlay badge, and clean cancellation on shutdown. When **Keep on disk** (`SamplerSettings::keepOnDisk`) is enabled or all offline parameters are at identity, Stage A is bypassed and `Sequencer` reads the raw buffer directly.

Stage A transforms execute in canonical order:

1. **Load Resample (`autoResample`)**: 4-point cubic Hermite sample-rate conversion when source rate differs from project/export rate.
2. **Boundary Trim (`smpStart`, `smpLength`)**: Slices `[smpStart, smpLength]` frames (clamped to `>= 1` frame) and remaps embedded cue markers.
3. **Silence Gate (`trimThreshold`)**: Strips trailing samples below `trimThreshold * 0.25` (retaining at least 16 frames).
4. **DC Offset (`removeDcOffset`)**: Subtracts per-channel arithmetic mean.
5. **Polarity (`reversePolarity`)**: Multiplies samples by `-1.0f`.
6. **Stereo Promotion & Swap (`swapStereo`)**: Promotes mono buffers to stereo when `fadeStereo` or `stereoDelay` is active, then swaps `L ↔ R`.
7. **Reverse (`reverse`)**: Reverses sample order in place (`x[N - 1 - n]`).
8. **Fade Stereo (`fadeStereo`)**: Applies a linear cross-channel pan ramp from Left to Right across duration.
9. **Legacy Valve DSP (`PrecomputedValve`)**: `boost` (`1.0 + 3.0 * boost`) + hard `clip`, `eqTilt` (1-pole around `1 kHz`), `rmMix`/`rmFreq` (`20 Hz – 5 kHz`), `cut`/`res` (2-pole TPT SVF), `reverbMix`/`reverbHall` (4-comb Schroeder), `stereoDelay` (`±20 ms` Haas), and `pogo` (`60 ms` exponential pitch drop).
10. **Fades & Crossfade (`fadeIn`, `fadeOut`, `crossfade`)**: Cosine S-curve fade-in/out ramps and equal-power tail-over-head loop crossfading.
11. **Normalize (`normalize`)**: Scales peak magnitude to `1.0f` (`0.0 dBFS`), guarded against silent buffers (`peak < 1e-7f`).
12. **Time Stretching (`StretchMode` / `src/engine/SamplerStretch.cpp`)**: Seven selectable modes:
    - `Resample`: Real-time speed/pitch coupled playback in Stage B.
    - `Stretch`: Real-time WSOLA pitch/tempo decoupling.
    - `Stretch Pro`: Offline/real-time stretch with `FORMANT` tilt filter (`1200 Hz` shelving tilt).
    - `e3 generic` / `e3 mono`: Offline WSOLA cross-correlation overlap-add time-stretcher + cubic Hermite pitch decoupling.
    - `Slice stretch` / `Slice map`: Offline cue-marker / transient-onset beat slicing across `stretchMul`, `stretchTimeBeats`, and `stretchPitchCents`.

### Stage B — Real-Time Polyphonic Voice Engine (`src/engine/Sequencer.cpp`)

All Stage B operations execute on the audio thread with zero locks and zero heap allocations:

- **Interpolation & Live Pitch/Stretch Updates**: 4-point cubic Hermite interpolation (`hermiteReadSample`), root-note offset (`misc.rootNote`, defaulting to `72` / `C5` to match `rackStepPitch`), master `pitchKnob * pitchRangeSemitones` (`1–48` semitones), and `stretchPitchCents` / `stretchMul` / `stretchTimeBeats` in `Resample` mode. Already-playing voices update pitch and `Resample` time-stretch speed dynamically in `automationControlFrames = 32` sub-blocks (`computeSamplerIncrement`).
- **Playhead & Looping**: Automatable `startOffset` and waveform click-to-audition (`LiveMidi::previewAt`) advance the initial frame without mutating `cachedSample`. `useLoopPoints` loops `[loopStart, loopEnd]`, with `pingPongLoop` reversing playhead direction at boundaries.
- **Declicking Modes (`DeclickMode`)**: Cosine S-curve micro-fades (`0.5 * (1 - cos(pi * t))`) at sample boundaries:
  - `Out only (no bleeding)`: `0 ms` in / `10 ms` out (active when sample boundaries are trimmed or offset via `SMP START`, `LENGTH`, or `START OFFSET`)
  - `Transient (no bleeding)`: `1.5 ms` in / `10 ms` out
  - `Transient (bleeding)`: `1.5 ms` in / `20 ms` out
  - `Generic (bleeding)`: `20 ms` in / `20 ms` out
  - `Smooth (bleeding)`: `100 ms` in / `100 ms` out
  - `Crossfade (bleeding)`: `200 ms` in / `200 ms` out
- **INS Articulators**: 5 independent `DAHDSR` envelopes + tempo-synced sine LFOs (`Pan`, `Volume`, `Mod X`, `Mod Y`, `Pitch`) and a 2-channel TPT State-Variable Filter (`Low Pass`, `Band Pass`, `High Pass`, automatable `Cut`/`Res`). Bypassed at zero CPU cost when inactive.
- **MISC Voice Allocation**: `cutGroup` / `cutByGroup` (`1–64`) cross-channel `5 ms` anti-click voice choking, `maxPolyphony` oldest-voice stealing, and `portamento` / `slideTimeMs` (`0–500 ms` UI knob).
- **Output Bus & Mixer Routing**: Optional `-3 dB` circular panning law (`circularPan`) and `MixSettings::gain` / `pan` / `muted` routed to the channel's assigned Mixer bus (`TRACK`).

## 4096-Bin Waveform Viewport & Playlist Linkage

- **Interactive Waveform Viewport (`WaveformView`)**: Builds a 4096-bin peak mipmap (up to `48,000,000` samples on UI/project load) with a beat grid, `START OFFSET` and `loopStart`/`loopEnd` markers, detected `stepLength` (`1–256`) + `tempoSyncLoop` badge, telemetry (`kHz`, bit depth, peak down to `-96 dBFS`, `REV` flag), mouse-wheel zoom (`0.02–1.0`) with an overview `<`/`>` strip, click-to-audition through the assigned Mixer track, and a dedicated **Stop Audition** vector button.
- **Playlist Audio Clip Linkage**: Double-clicking a Playlist audio clip or choosing **Open in Channel Sampler...** opens its Channel Sampler (`openAudioAssetInSampler`). Any edits (`Reverse`, Precomputed Valve/Tools, live `PITCH`/`RANGE`, `Time stretching`, `START OFFSET`, `Loop`, `INS`, `VOL`/`PAN`/Mute, `TRACK` routing) reflect live in Playlist clip waveforms, tags, widths, Song playback, and `WavExport`.

## Window Chrome & Live Theme Sync

`ChannelSamplerWindow` derives from `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`) and attach/detach subwindow hosting (title-bar **Detach** `↗` / **Attach** `↙` button or double-click). `ChannelSamplerEditor::applyTheme(const WorkspaceTheme&)` maps every control, knob arc, LED toggle, LCD spinner, waveform view, and envelope plot to `workspace::PluginColours` so all 9 presets (including light-mode **Daylight Studio**) and custom overrides update live—with zero DSP or runtime performance changes. See [Workspace UI specification](WORKSPACE_UI_SPEC.md).

## Persistence & Offline Export

- **JSON Schema (`src/storage/ProjectSerializer.cpp`)**: Channels persist non-default `SamplerSettings` under `"sampler"` (schema `v10+`). Schema `>= v12` defaults `misc.rootNote` to `72` (`C5`), whereas `< v12` projects preserve `60` (`C4`) on load.
- **WAV Metadata & Export (`src/storage/WavExport.cpp`)**: `decodeSample()` extracts bit depth (`bitsPerSample`), `cue ` slice offsets, and `smpl` loop points. `WavExport` rebuilds `cachedSample` at the target export sample rate (`44.1 kHz` or `48 kHz`) before offline rendering.
