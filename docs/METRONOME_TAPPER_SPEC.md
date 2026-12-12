# Metronome and Tempo Tapper specification

Musika includes a sample-accurate metronome engine (`MetronomeBank`), recording precount, preview mixer bus routing, offline export suppression, and a floating **Tempo Tapper** (`Ctrl+F5`). Global metronome preferences persist in `workspace.xml`, while project tempo persists per `.musika` project.

## Transport controls and shortcuts

| Control | Shortcut | Left-click | Right-click |
| --- | --- | --- | --- |
| **Metronome** | `Ctrl+M` | Toggle click on/off | Choose click sound, time signature, gain (`-12` to `+12 dB`), preview mixer track, or audition Beat 1 |
| **Recording precount** | `Ctrl+P` | Cycle `Off` → `1 Bar` → `2 Bars` | Choose `Off`, `1 Bar`, `2 Bars`, or toggle **Precount only when recording** |
| **Tempo** | — | Drag vertically or double-click to edit BPM | Open **Tempo Tapper** (`Ctrl+F5`) or reset to `130.0 BPM` |
| **Tempo Tapper** | `Ctrl+F5` | Open or focus the Tempo Tapper window | — |

All three shortcuts (`Metronome`, `Recording precount`, `Tempo tapper`) can be rebound under **Settings → Workspace → Keyboard shortcuts**.

## 8-stage signal flow

```mermaid
flowchart LR
    Tap["01 // TempoTapper<br/>steady_clock, Δt avg<br/>2.5s reset, Sync, ±2% Nudge"] --> Clock["02 // Beat Clock<br/>Project BPM × Nudge<br/>Kahan sub-sample step"]
    UI["Transport & Precount<br/>Ctrl+M / Ctrl+P"] --> Sched["03 // Lookahead & Precount<br/>Sample-exact beat trigger<br/>Negative-bar countdown"]
    Tap -->|"Sync phase"| Sched
    Clock --> Sched
    Bank["04 // Resident PCM Bank<br/>5 f32 presets in RAM"] --> Resample["05 // Beat 1 Resampler<br/>4-pt Hermite interp<br/>+500c (1.33484x) Downbeat"]
    Sched --> Resample
    Resample --> Clip["06 // Gain & Soft-Clipper<br/>Linear ≤ 0 dB<br/>tanh() limiter > 0 dB"]
    Clip --> Bus["07 // Preview Bus Router<br/>Master or Insert 1–N"]
    Bus --> Gate["08 // Export Gate<br/>renderMode hard mute"]
```

### 1. Resident click bank and Beat 1 pitch accenting
- `MetronomeBank` (`src/engine/Metronome.cpp`) pre-synthesizes 5 mono 32-bit float `Sample` buffers at 44.1 kHz during initialization (`Hi-hat`, `Tick`, `Beep`, `Cowbell`, `Pulse`) with zero disk I/O or heap allocations on the audio thread.
- Beat 1 downbeats are resampled in real time via 4-point cubic Hermite interpolation (`hermiteSample`) at `2^(+500/1200) ≈ 1.33483985x` speed (`+500 cents`, `1.0` gain), while off-beats play at `1.0x` speed (`0.72` gain).
- Supported meters for metronome bar accenting and transport position formatting are `4/4`, `3/4`, `5/4`, and `6/8` (where `6/8` ticks eighth-note subdivisions with a Beat 1 accent every 6 ticks).

### 2. Gain and `> 0 dB` soft-clipper
- `applyMetronomeGainAndClip` applies linear attenuation from `-12.0 dB` to `0.0 dB` (unity).
- Pushing gain above `0.0 dB` (up to `+12.0 dB`) engages a normalized soft-knee waveshaper `tanh(x * g) / tanh(g)` so cue clicks remain punchy without hard digital wrapping.

### 3. Recording precount (`Ctrl+P`)
- When armed with `1 Bar` or `2 Bars` of precount (recording-only by default, or on every Play when **Precount only when recording** is unchecked), `Sequencer::render()` counts down negative bars (`-1 : 01`, `-2 : 01`) before entering beat `0.0`.
- During precount, metronome clicks are forced audible even if `Ctrl+M` is disabled, while pattern/song playback and live MIDI note capture remain suppressed until Bar 1 Beat 1 begins.

### 4. Preview mixer routing and offline export gate
- **Preview mixer track** (configured from the Metronome right-click menu or **Settings → Audio**) routes the click signal to `Master` or any `Insert` bus (`1..N`).
- When another mixer track is soloed, active metronome and tap-audition voices remain audible on Master while keeping unsoloed channel audio silenced.
- `WavExport` enables `sequencer.setRenderMode(true)` so offline 24-bit WAV exports never contain metronome or tap-audition clicks.

## Tempo Tapper (`Ctrl+F5`)

Open the floating **Tempo Tapper** window (`src/ui/TempoTapperDialog.cpp`) via `Ctrl+F5`, the transport **Tempo Tapper** icon button, or right-clicking the **BPM** control.

| Feature | Behavior |
| --- | --- |
| **Tap Pad** | Click, touch, or press `T` / `Enter` to tap. Features a 4-tap group LED strip, animated ripple, and a `2500 ms` inactivity countdown bar. |
| **Rolling Δt Averager** | `TempoTapper` (`src/engine/TempoTapper.cpp`) uses `std::chrono::steady_clock` timestamps with a `40 ms` debounce, maintaining up to 10 recent inter-tap intervals and flushing automatically after `2500 ms` of inactivity. |
| **Apply** | When ON (default), updates project BPM immediately from tap #2 onward. When OFF (**Preview** mode), displays detected BPM with a manual **Apply BPM** button. |
| **Mute** | Silences tap pad audition clicks when tapping along to external audio. |
| **Sync** | Re-anchors the running metronome's Beat 1 phase directly to each tap. |
| **Round** | Snaps the detected BPM to the nearest whole integer. |
| **− Nudge / Nudge +** | Momentarily scales playback tempo by `0.98x` (`-2%`) or `1.02x` (`+2%`) while held, restoring exact base BPM on release. |
| **Telemetry & Graph** | Displays tap count, last $\Delta t$, rolling average $\bar{\Delta t}$, jitter ($\sigma$ ms), and a 10-bar interval chart with a dashed mean reference line. |
