# OCTAFORM workstation specification

Add **OCTAFORM** from the Channel Rack **+ Instrument** menu (or from the Browser under **PLUGINS → Generators** by dragging it into the workspace or Channel Rack). The editor opens with **Acoustic Grand Piano** (GM1 program 1) loaded. Play the built-in 2-octave keyboard, use Musika's typing piano or a USB MIDI controller, draw notes in the Piano Roll, or import a Standard MIDI File (`.mid`). Reopen the editor with **Open instrument** in the Channel panel. OCTAFORM's stereo output follows the channel's gain, pan, mute, and Mixer destination.

OCTAFORM ships **148 factory presets** synthesized entirely in real time with zero external samples or third-party dependencies:

- **128 GM1 Melodic Programs** (`gm-1`–`gm-128`, wire bytes `0`–`127`) across 16 instrument families
- **8 Studio Drum Kits** (`kit-1`–`kit-8`): **Standard**, **Room**, **Power**, **Electronic**, **Analog 808**, **Jazz**, **Brush**, and **Orchestra**
- **12 808 Sub Presets** (`sub-1`–`sub-12`): **OF-808 Classic Bridged-T**, **Punchy Sub**, **Short Thump**, **Drill Glide**, **Warm Sub**, **Tube Overdrive**, **Wavefold Fuzz**, **Dark Boom**, **West Coast Slap**, **Metallic FM Grit**, **Concert Long Sub**, and **Pure Sub Sine**

A completed control gesture, preset selection, or **Send to Piano Roll** action commits a single project undo step. Use **Panic / Stop** in the top bar (or closing the window) to silence all active voices and stop internal audition sequencers immediately.

## Editor (5 views)

The top bar (`56 px`) houses the **OF / OCTAFORM** badge, five view tabs, the active preset pill with a live audio activity indicator, a compact **CPU / RAM / Active Voices** monitor pill, and **Panic / Stop**.

- **Performance & Memory Monitor**: Polls Audio CPU (percentage of the audio buffer deadline), Musika working-set RAM, and live active voices (`melodic + drum + 808`) at a throttled `500 ms` interval (matching Hexion's monitor), displayed as e.g. `CPU 12% · RAM 184 MB · 4v`. The pill highlights **amber** when Audio CPU `≥ 70%` or active voices `≥ 24`, and **coral** when Audio CPU `≥ 90%`. The preset pill hides gracefully when needed to keep controls legible down to the `1060 px` minimum window width.
- **Window Chrome & Live Theme Sync**: `OctaformWindow` derives from `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`) and attach/detach subwindow hosting (title-bar **Detach** `↗` / **Attach** `↙` button or double-click). `OctaformEditor::applyTheme(const WorkspaceTheme&)` updates all cards, controls, canvases, tables, keyboard contrast, and the performance pill via `workspace::PluginColours` across all 9 presets (including light-mode **Daylight Studio**) and overrides—with zero DSP or runtime performance changes. See [Workspace UI specification](WORKSPACE_UI_SPEC.md).

| View | Controls and workflow |
| --- | --- |
| **Workstation** | Preset bar (program tag, title, `<` / `>`, 148-preset dropdown, **Demo Phrase**, **Sustain: OFF/ON**, Velocity slider), 4-mode real-time analyzer (**Waveform**, **Spectrum**, **Stereo**, **Vector**) with **GM 11 kHz Cutout** toggle, 8 context-aware vertical Macro faders (`0–100%`), 3 sub-tabs (**AHDSR Envelopes**, **Master FX Rack**, **Quick Preset Browser**), and a playable 2-octave keyboard. |
| **GM1 Bank (128)** | Three-column master-detail browser: search + 16 family filter buttons, scrollable GM1 program table (1-based program `1–128` and 0-based wire byte `0–127`), and an Acoustic Physics Inspector displaying Excitation, Resonator, Harmonics, Macro Targets, **Audition**, **Play Musical Phrase**, and **Load into Workstation**. |
| **Drums & Percussion** | 8 Studio Drum Kit buttons, inline **Room Mix**, **OH Width**, and **Tape Glue** sliders, **Play Kit Groove**, and two sub-tabs: **Core 12 Pads + 6-Lane 16-Step Sequencer** (with **Play**, **Clear**, **BPM**, **Swing**, 6 genre patterns, and **Send to Piano Roll**) and **Complete 47-Key GM1 Percussion Map (35-81)** (category filters and live `CH1–CH4` choke readout). |
| **808 Sub Lab** | 12 studio 808 preset buttons, `30 Hz–1 kHz` sub harmonic analyzer with live pitch readout (`last808Hz`), **Cut Itself (Mono 4ms)** and **90 Hz Sub-Safe Crossover** toggles, 5 saturation mode pills (`Clean`, `Tape`, `Tube`, `Clip`, `Fold`), 2×4 sculptor sliders, C1–C2 Sub Pads (MIDI `24–36`), and a 16-step 808 sequencer (trigger, note picker, slide toggle, disabled **Backing Drums** indicator, **BPM**, 4 genre patterns, and **Send to Piano Roll**). |
| **Architecture & Spec** | Four read-only reference sub-tabs: **Engine Pipeline**, **Acoustic Physics & 11 kHz Cutout** (live `cutoutMagnitude()` curve), **MIDI Import Pipeline**, and **C++20 DSP Spec & Verification** (with a 10-point checklist). |

### Workstation sub-tabs, analyzer, and keyboard

- **Real-Time Analyzer**: Reads a lock-free `4096`-frame stereo `ScopeRingBuffer`. **Spectrum** runs a 1024-point Hann-windowed FFT and overlays the analytic **GM 11 kHz Cutout** notch response in amber when enabled. Idle gating skips scope reads and FFT repaints when no audio is active.
- **AHDSR Envelopes**: Dual envelopes (**Vol** and **Flt**) with interactive curve canvases and Attack → Hold (before Decay) → Decay → Sustain → Release sliders.
- **Master FX Rack**: Per-effect bypass toggles and parameters for **Analog Saturation**, **Stereo Chorus**, **Tempo Echo**, **Concert Hall**, **Soft Limiter**, and **Master Gain**.
- **Quick Preset Browser**: Filters all 148 presets by **All (148)**, **Melodic (128)**, **Drums (8)**, or **808 (12)** with live text search and **Audition** / **Load Selected** controls.
- **2-Octave Keyboard**: Spans `C` to `C+24` across base octaves `1–5` (`-` / `+` buttons), responds to vertical click position for velocity, maps QWERTY keys (`Z–M` lower octave, `Q–U` upper octave, `Space` sustain), and shows the latest MIDI note and frequency in Hz.

## Signal flow and routing

```mermaid
flowchart LR
    Input["MIDI, Piano Roll, Keyboard & Sequencers"] --> Voices["Pre-allocated Voice Pools (32 Melodic / 32 Drum / 1 Mono 808)"]
    Voices -->|"Melodic (16 GM1 models)"| Sum["Stereo Bus Sum"]
    Voices -->|"Drum (47-key + CH1-CH4 choke)"| DrumBus["Drum Room Bus & Tape Glue"]
    DrumBus --> Sum
    Voices -->|"808 Sub (Bridged-T + 4 ms cut)"| Xover["90 Hz Sub-Safe Crossover & Sat"]
    Xover --> Sum
    Sum --> Cutout["GM 11 kHz Cutout (RBJ Notch)"]
    Cutout --> Sat["Analog Saturation & Tone LPF"]
    Sat --> Chorus["Stereo Chorus"]
    Chorus --> Delay["Tempo Echo Delay"]
    Delay --> Reverb["Concert Hall Reverb (Hadamard FDN)"]
    Reverb --> Gain["Master Gain"]
    Gain --> Limiter["Soft Limiter"]
    Limiter --> Mixer["Musika Mixer"]
    Limiter -.-> Scope["ScopeRingBuffer (4096) & Telemetry"]
```

All delay lines, chorus buffers, reverb tanks, and voice pools are pre-allocated in `Engine::prepare()` and `Effects::prepare()` with `juce::ScopedNoDenormals`. No heap allocations or locks occur during audio rendering.

### Patch parameters and ranges

| Section | Parameter | Range | Default |
| --- | --- | --- | --- |
| **Macros** | 8 context-aware macros | `0.0–1.0` (`0–100%` in UI) | Per preset |
| **Vol / Flt AHDSR** | Attack / Hold / Decay / Sustain / Release | A `0.002–1.0 s`, H `0.0–0.5 s`, D `0.03–2.0 s`, S `0.0–1.0` (Vol floor `0.05`), R `0.03–2.5 s` | Vol `0.010 / 0.040 / 0.380 / 0.68 / 0.320`, Flt `0.012 / 0.030 / 0.300 / 0.50 / 0.260` |
| **GM 11 kHz Cutout** | Enabled / Center / Q | On/Off, `2,000–18,000 Hz`, Q `0.5–20.0` | On, `11,000 Hz`, Q `9.5` |
| **Drum Bus** | Room Mix / OH Width / Tape Glue / Kit Pitch / Decay Scale / Snare Wire | `0–0.8`, `0–1`, `0–1`, `-12..+12 st`, `0.25–3.0×`, `0–2.0×` | `0.28`, `0.75`, `0.32`, `0.0 st`, `1.0×`, `1.0×` |
| **808 Sub** | Pitch Drop / Punch Time / Click / Decay / Drive / Tone LPF / Glide / FM Grit | `0–36 st`, `8–60 ms`, `0–1`, `0.3–2.5 s`, `0–1`, `240–3,200 Hz`, `10–180 ms`, `0–0.6` | `18 st`, `26 ms`, `0.22`, `1.25 s`, `0.18`, `950 Hz`, `35 ms`, `0.0` |
| **808 Options** | Sat Mode / Cut Itself (Mono 4ms) / 90 Hz Sub-Safe Crossover | `Clean`, `Tape`, `Tube`, `Clip`, `Fold`; On/Off; On/Off | `Clean`, On, On |
| **Analog Saturation** | Enabled / Drive / Tone | On/Off, `0–1`, `1,500–18,000 Hz` | On, `0.18`, `12,000 Hz` |
| **Stereo Chorus** | Enabled / Rate / Mix | On/Off, `0.1–4.0 Hz`, `0–0.8` | Off, `0.8 Hz`, `0.22` |
| **Tempo Echo Delay** | Enabled / Time / Feedback / Mix | On/Off, `0.06–0.75 s`, `0–0.75`, `0–0.6` | On, `0.28 s`, `0.26`, `0.12` |
| **Concert Hall Reverb** | Enabled / Mix | On/Off, `0–0.8` | On, `0.24` |
| **Soft Limiter & Out** | Limiter Enabled / Threshold / Master Gain | On/Off, `-24.0..0.0 dBFS`, `0.0–1.0` | On, `-4.0 dBFS`, `0.78` |

## Acoustic physics models

### GM1 melodic families (programs 1–128)

| Family | Programs | Model | Core synthesis |
| --- | --- | --- | --- |
| **Piano** | 1–8 | Fletcher Piano (`7–8` Thiran Waveguide) | Velocity-coupled felt hammer strike + keybed thump into 32 stiff-string partials with Weinreich dual-decay and trichord unison beating |
| **Chromatic Percussion** | 9–16 | Modal Idiophone | Hard/soft mallet transient driving inharmonic bar/bell eigenfrequency resonator bank |
| **Organ** | 17–24 | 9-Drawbar Additive | Key-click transient + 9 harmonic drawbars with rotary horn/rotor AM/FM modulation |
| **Guitar** | 25–32 | Thiran Waveguide | Smoothed triangular pluck into dual-polarization Thiran all-pass string + guitar body modes |
| **Bass** | 33–40 | Waveguide / Sub (`33` Thiran Waveguide) | Finger/pick/slap transient into low-tension Thiran string or resonant subtractive ladder |
| **Strings** | 41–48 | Helmholtz 7-Band (`46–47` Thiran, `48` Modal) | Stick-slip bow friction + rosin noise into 7-band wood-body modal bank (`A0`, `B1-`, `B1+`, Bridge Hill) with delayed wrist vibrato |
| **Ensemble** | 49–56 | Multi-Voice Choir/Str | Staggered multi-player bow or 5-formant vocal excitation with stereo spread |
| **Brass** | 57–64 | Lip-Reed Brass | Lip-reed pressure pulse with micro pitch-scoop through brass bore + bell radiation filter |
| **Reed** | 65–72 | Conical Reed | Cane reed vibration + breath noise into conical/cylindrical bore resonance |
| **Pipe** | 73–80 | Air-Jet Pipe | Edge-tone air-jet chiff + breath turbulence in open/stopped cylindrical pipe |
| **Synth Lead** | 81–88 | Analog / FM Lead | PolyBLEP detuned saw/square/FM carriers into 24 dB resonant ladder filter |
| **Synth Pad** | 89–96 | Evolving Pad | Multi-voice detuned bank with slow sweeping low-pass filter and stereo hall |
| **Synth Effects** | 97–104 | FM / Spectral FX | Inharmonic FM operators and filtered noise with band-pass sweeps and echoes |
| **Ethnic** | 105–112 | World Waveguide (`109` Modal, `111` Helmholtz) | Plucked bridge/plectrum or double-reed excitation with nonlinear sitar jawari buzz, bagpipe drone, or shanai reed |
| **Percussive** | 113–120 | Tuned Membrane/Bar | Mallet/stick strike into tuned Bessel membrane or metallic bar modes (including reverse cymbal swell) |
| **Sound Effects** | 121–128 | Procedural SFX | Filtered noise bursts, FM rings, and pitch sweeps through formant/band-pass filters |

### Key DSP architectures

- **Fletcher 32-Partial Piano**: Renders 32 stiff-string quadrature partials with velocity-coupled hammer brightness, raised-cosine keybed thump, Weinreich dual-decay coupling, and trichord unison beating.
- **Thiran Waveguide**: Uses a dual-polarization 1st-order Thiran fractional all-pass delay line excited by a smoothed triangular pluck at pick-ratio $\beta$, coupled to body resonances and optional drive or sitar jawari bridge buzz.
- **Helmholtz 7-Band Bowed Strings**: Combines stick-slip bow friction and rosin noise with a 7-band measured wood-body modal bank (`A0`, `B1-`, `B1+`, Bridge Hill) and delayed wrist vibrato; Ensemble programs extend this to multi-player and 5-formant vocal textures.
- **Bessel Drums, B20 Cymbals & CH1–CH4 Choke**: Uses circular Bessel membrane mode ratios (`{1.00, 1.59, 2.14, 2.30, 2.65}`) with pitch droop and `3.5 ms` snare-wire lag, 22-partial B20 bronze cymbals, 5-flam claps, Euler-Bernoulli woodbars, stochastic jingle/bead grains, dual-square metallic cowbell/agogo, vibraslap, pea whistle FM, guiro, cuica, and triangles. Choke groups `CH1–CH4` apply a `14 ms` exponential choke fade. Drum voices pass through stereo overhead panning and the Drum Bus (early reflections, damped stereo room reverb, and parallel soft-knee tape glue compressor) before entering the master chain.
- **Bridged-T 808 Sub & 90 Hz Crossover**: Runs as a dedicated mono voice (`max808Voices = 1`) with an optional `4 ms` cut-itself fade, exponential pitch drop from the punch envelope, click transient, decay tail, FM grit, and portamento/slide tracked from `last808Hz`. When **90 Hz Sub-Safe Crossover** is enabled, frequencies below `90 Hz` stay clean while the upper band passes through the selected waveshaper (`Clean`, `Tape`, `Tube`, `Clip`, or `Fold`) and tone low-pass filter.
- **GM 11 kHz Cutout**: A toggleable RBJ notch filter (default enabled, `11,000 Hz`, `Q = 9.5`) positioned ahead of the master saturation and FX rack. The analytic helper `octaform::cutoutMagnitude()` returns the linear gain response shared by the live **Spectrum** overlay, the **Architecture & Spec** curve diagram, and automated unit tests (flat `1.0` when disabled).

## Drums, percussion map, and Piano Roll export

### Studio Drum Kits and genre patterns

| Kit | ID | Pitch | Decay | Room | Wire |
| --- | --- | --- | --- | --- | --- |
| **Standard** | `kit-1` | `0.0 st` | `1.00×` | `0.28` | `1.00×` |
| **Room** | `kit-2` | `-0.5 st` | `1.18×` | `0.54` | `1.12×` |
| **Power** | `kit-3` | `-1.5 st` | `1.14×` | `0.42` | `1.25×` |
| **Electronic** | `kit-4` | `+1.0 st` | `0.82×` | `0.12` | `0.85×` |
| **Analog 808** | `kit-5` | `-2.5 st` | `1.48×` | `0.10` | `0.75×` |
| **Jazz** | `kit-6` | `+2.2 st` | `0.94×` | `0.32` | `0.88×` |
| **Brush** | `kit-7` | `+0.8 st` | `0.92×` | `0.36` | `1.35×` |
| **Orchestra** | `kit-8` | `-2.2 st` | `1.68×` | `0.62` | `0.95×` |

The 6-lane, 16-step sequencer maps lanes to MIDI notes `36` (Kick), `38` (Snare), `42` (Closed HH), `46` (Open HH), `45` (Mid Tom), and `39` (Clap) with 3-state cells (`0` off, `1` normal `0.70`, `2` accent `0.96`). Built-in patterns are **Rock** (`110 BPM`), **Jazz Swing** (`132 BPM`), **Boom-Bap** (`92 BPM`), **Funk** (`106 BPM`), **808 Trap** (`140 BPM`), and **Brush Ballad** (`76 BPM`).

**Send to Piano Roll** calls `drumPatternToMidiNotes()`: each active cell becomes a `1`-step note, with odd steps shifted forward by `round(swing * 0.45 * ticksPerStep)` (swing clamped `0.0–0.60`, timestamps clamped to the bar). The 808 Lab offers **Trap** (`140 BPM`), **Drill Slides** (`144 BPM`), **Boom-Bap Sub** (`94 BPM`), and **Heavy Phonk** (`136 BPM`); its **Send to Piano Roll** button calls `sub808PatternToMidiNotes()`, setting `NoteFlags::slide` on slide steps and sustaining each note to the next active step or bar end when `baseDurationSteps <= 0`. The **Backing Drums** toggle is intentionally disabled for single-timbral 808 channels; add a separate OCTAFORM Drum Kit channel for backing drums.

### Complete 47-key GM1 percussion map (MIDI notes 35–81)

| Note | Name | Category | Choke | Description | Default Pan |
| --- | --- | --- | --- | --- | --- |
| 35 | Acoustic Bass Drum | Kick/Snare | — | Bessel Membrane + Felt Beater | `0.00` |
| 36 | Bass Drum 1 | Kick/Snare | — | Punchy Batter + Cavity | `0.00` |
| 37 | Side Stick | Kick/Snare | — | Hollow Wood Rim Knock | `0.00` |
| 38 | Acoustic Snare | Kick/Snare | — | Bessel Shell + 3.5ms Wires | `0.00` |
| 39 | Hand Clap | Kick/Snare | — | 5-Flam Palm Cavity | `0.00` |
| 40 | Electric Snare | Kick/Snare | — | Rimshot + Snare Wires | `0.00` |
| 41 | Low Floor Tom | Toms | — | Bessel Membrane Droop | `+0.58` |
| 42 | Closed Hi-Hat | Cymbals | **CH1** | B20 Bronze (CH1) | `-0.35` |
| 43 | High Floor Tom | Toms | — | Bessel Membrane Droop | `+0.38` |
| 44 | Pedal Hi-Hat | Cymbals | **CH1** | B20 Bronze Foot (CH1) | `-0.35` |
| 45 | Low Tom | Toms | — | Bessel Membrane Droop | `+0.15` |
| 46 | Open Hi-Hat | Cymbals | **CH1** | B20 Bronze Open (CH1) | `-0.35` |
| 47 | Low-Mid Tom | Toms | — | Bessel Membrane Droop | `-0.10` |
| 48 | Hi-Mid Tom | Toms | — | Bessel Membrane Droop | `-0.32` |
| 49 | Crash Cymbal 1 | Cymbals | — | 22-Partial B20 Swell | `-0.48` |
| 50 | High Tom | Toms | — | Bessel Membrane Droop | `-0.55` |
| 51 | Ride Cymbal 1 | Cymbals | — | B20 Bronze Tip Ping | `+0.48` |
| 52 | Chinese Cymbal | Cymbals | — | Trashy B20 Mid Modes | `0.00` |
| 53 | Ride Bell | Cymbals | — | Bronze Bell Harmonics | `+0.48` |
| 54 | Tambourine | Latin | — | Stochastic Jingle Grains | `0.00` |
| 55 | Splash Cymbal | Cymbals | — | Fast B20 Bronze Splash | `0.00` |
| 56 | Cowbell | Latin | — | Dual Square Metallic | `0.00` |
| 57 | Crash Cymbal 2 | Cymbals | — | Bright B20 Bronze Crash | `+0.42` |
| 58 | Vibraslap | Aux | — | Rattling Wood Cavity | `0.00` |
| 59 | Ride Cymbal 2 | Cymbals | — | Warm B20 Ride Wash | `0.00` |
| 60 | Hi Bongo | Latin | — | Tight Hand Membrane | `0.00` |
| 61 | Low Bongo | Latin | — | Warm Hand Membrane | `0.00` |
| 62 | Mute Hi Conga | Latin | — | Damped Conga Slap | `0.00` |
| 63 | Open Hi Conga | Latin | — | Resonant Conga Shell | `0.00` |
| 64 | Low Conga | Latin | — | Deep Conga Cavity | `0.00` |
| 65 | High Timbale | Latin | — | Metallic Rim Timbale | `0.00` |
| 66 | Low Timbale | Latin | — | Resonant Timbale Shell | `0.00` |
| 67 | High Agogo | Latin | — | Metallic Bell Modes | `0.00` |
| 68 | Low Agogo | Latin | — | Low Bell Modes | `0.00` |
| 69 | Cabasa | Latin | — | Stochastic Bead Scrape | `0.00` |
| 70 | Maracas | Latin | — | Stochastic Bead Shake | `0.00` |
| 71 | Short Whistle | Aux | **CH2** | Pea Whistle FM (CH2) | `0.00` |
| 72 | Long Whistle | Aux | **CH2** | Pea Whistle FM (CH2) | `0.00` |
| 73 | Short Guiro | Latin | **CH3** | Wood Notch Scrape (CH3) | `0.00` |
| 74 | Long Guiro | Latin | **CH3** | Wood Notch Scrape (CH3) | `0.00` |
| 75 | Claves | Latin | — | Euler-Bernoulli Woodbar | `0.00` |
| 76 | Hi Wood Block | Latin | — | Euler-Bernoulli Woodbar | `0.00` |
| 77 | Low Wood Block | Latin | — | Euler-Bernoulli Woodbar | `0.00` |
| 78 | Mute Cuica | Aux | **CH4** | Friction Drum (CH4) | `0.00` |
| 79 | Open Cuica | Aux | **CH4** | Friction Drum (CH4) | `0.00` |
| 80 | Mute Triangle | Aux | — | Damped Steel Bar | `0.00` |
| 81 | Open Triangle | Aux | — | Ring Steel Bar Modes | `0.00` |

## Standard MIDI File (`.mid`) import pipeline

Choose **File → Import MIDI (.mid)...** to run the clean-room SMF importer (`src/storage/MidiImporter.h/.cpp`):

1. **Validation & safety bounds**: Rejects missing/unreadable files, files larger than `16 MB`, invalid `MThd` headers, track counts outside `1–128`, zero timing divisions, and files exceeding `200,000` total notes.
2. **Tempo & tick conversion**: Reads the first tempo meta-event clamped to `20–400 BPM` (prior to SMPTE conversion when applicable) and converts source PPQ or SMPTE timestamps into Musika's `960 PPQ` (`engine::ticksPerBeat`).
3. **Channel extraction**: Groups events across MIDI channels `1–16`. Each melodic channel uses its first Program Change (`0xCn`, wire `0–127` → GM1 `1–128`, defaulting to `1`) and is named from `gmProgram(program).name`. Channel `10` always maps to `Drum Kit (Ch.10)` with GM1 notes `35–81` preserved.
4. **Note pairing & sustain**: Uses a FIFO active-note queue for overlapping pitches on the same note number, treats note-on velocity `0` as note-off, extends held releases while `CC64` sustain is active, and flushes dangling notes at track end.
5. **Project application**: `applyMidiImport()` creates one **OCTAFORM** channel per imported track (`factoryDrumKitPatch(0)` for Ch.10, `factoryMelodicPatch(program)` for melodic channels, respecting `maxChannels` and reporting any skipped tracks), appends notes into `patterns.front().data` (extending pattern bars up to `maxPatternBars` and clamping per-channel notes to `maxNotesPerChannel`), switches the active view to pattern 1 (`activePattern = 0`) so imported notes are immediately visible, refreshes the `bars` selector, pickers, routing, and mixer, and commits a single undo step. Project BPM is updated only when the project has no placed clips and no existing pattern sequences.

## Voice pools, project state, and export

- **Voice allocation & safety**: Fixed pools of `32` melodic voices (stealing oldest releasing voice first, then oldest held with a `4 ms` de-click fade; releasing melodic voices auto-cull after `256` silent frames), `32` drum voices, and `1` mono 808 voice. Dual waveguide delay lines share a single contiguous `wgPool` allocation (`~1.30 MB` total per `Engine` @ `48 kHz`, saving `~600 KB` vs. per-voice vectors), with hoisted per-chunk envelope/filter math, cached SVF coefficients, trailing modal-partial pruning, and silent-block FX bypass. Supports sustain pedal holding, Color-Group-isolated Slide and Portamento, `0.24 s` live audition auto-release, mid-block panic/recovery, and smooth live tail retention in `Sequencer`.
- **Telemetry**: Lock-free `EngineTelemetry` atomics publish active melodic/drum/808 voice counts, smoothed peak L/R levels, `last808Hz`, `lastChokeGroup`, and limiter gain reduction (dBFS `<= 0`).
- **Project schema v13**: Projects containing any `ProcessorKind::octaform` (`10`) channel save at **schema v13** (`octaform::patchSchemaVersion = 13`) with each channel's encoded `octaformPatch` payload (missing fields fall back safely to sanitized defaults; non-object payloads including arrays are rejected via `getDynamicObject() == nullptr` and fail load cleanly; `Patch::operator==` compares content fields excluding `revision`). Projects without OCTAFORM channels continue to save as **`<= v12`**.
- **Offline WAV export parity**: `WavExport` creates independent offline `HostedProcessor` runtimes for every OCTAFORM channel referenced by placed Playlist clips and renders through the Master mix to the final clip boundary. Leave enough space after the final note to capture reverb or delay tails.
