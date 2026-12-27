# KINETIK drum kit plugin specification

Add **KINETIK** from the Channel Rack **+ Instrument** menu (or from the Browser under **PLUGINS → Generators** by dragging it into the workspace or Channel Rack). The editor opens with the **Kinetic Analog** starter kit loaded on **Bank A**. Play the velocity-sensitive 4×4 MPC-style pads directly, trigger them with your laptop keyboard (`1234` / `QWER` / `ASDF` / `ZXCV`), use Musika's global **Typing Piano** (`Ctrl+T`) or a USB MIDI controller, or sequence patterns in the Piano Roll. Reopen the editor with **Open instrument** in the Channel panel. KINETIK's stereo output follows the channel's gain, pan, mute, and Mixer destination.

KINETIK ships **3 built-in synthesized starter kits** (96 deterministic C++20 drum voices with zero external sample files required) and supports importing custom royalty-free local one-shot sample folders into a 2-bank, **32-pad** kit (`Bank A` pads `0–15`, `Bank B` pads `16–31`):

- **Kinetic Analog** (`analog`): Balanced classic drum synthesis with `Linear` velocity curve, mild bus drive (`0.14`), glue compression (`0.22`), and room ambience (`0.18`).
- **Tight Punch** (`punch`): Snappier transient decays (`0.72×` pad decay), `Hard` velocity curve, firmer bus drive (`0.20`), tighter glue compression (`0.34`), and drier room (`0.12`).
- **Deep Sub** (`sub`): Extended low-end decays (`1.28×` on Kick and 808 Sub pads, `+0.10` 808 drive), `Soft` velocity curve, warmer downward tone tilt (`-0.18`), and deeper room (`0.22`).

A completed control gesture, kit switch, folder import, or manual pad assignment commits a single project undo step. Use **Panic / Stop** in the top bar (or press `Escape` / close the window) to silence all active voices immediately.

## Editor (4 views)

The top bar (`56 px`) houses the **KN / KINETIK** badge, the kit selector (`Kinetic Analog`, `Tight Punch`, `Deep Sub`, or the active custom kit name), **Import Kit Folder...**, **Bank A** / **Bank B** toggles, four view tabs (**Pads**, **Pad Editor**, **Bus FX**, and **Unmapped / Map** — displaying a live amber count badge `Map (N)` when unresolved items need review), a compact **CPU / RAM / Active Voices** monitor pill, and **Panic / Stop**.

- **Performance & Memory Monitor**: Polls Audio CPU (percentage of the audio buffer deadline), Musika process working-set RAM, shared KINETIK sample pool RAM, and live active voices at a throttled `500 ms` interval (matching Hexion and OCTAFORM), displayed as `CPU X% · RAM Y MB (Smp Z MB) · Nv`. The pill highlights **amber** when Audio CPU `≥ 70%` or active voices `≥ 48`, and **coral** when Audio CPU `≥ 90%`. Hovering reveals a tooltip breaking down deadline share, process working set, shared sample pool bytes, active voices out of `64`, and cumulative voices stolen.
- **Window Chrome & Live Theme Sync**: `KinetikWindow` derives from `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`) and attach/detach subwindow hosting (title-bar **Detach** `↗` / **Attach** `↙` button or double-click). `KinetikEditor::applyTheme(const WorkspaceTheme&)` updates all pads, canvases, mapper table rows, controls, banners, and the performance pill via `workspace::PluginColours` across all 9 presets (including light-mode **Daylight Studio**) and overrides—with zero DSP or runtime performance changes. See [Workspace UI specification](WORKSPACE_UI_SPEC.md).

| View | Controls and workflow |
| --- | --- |
| **Pads** | Bottom-to-top 4×4 MPC pad grid (`16` pads per bank). Directly above each pad button sits a compact **variant dropdown** (`ComboBox`) listing every sample variant mapped to that pad plus **+ Load WAV...** for instant switching. Below the grid, a **Selected-Pad Quick Strip** provides a draggable waveform trim preview and sliders for **Gain**, **Pan**, **Tune**, **Decay**, **Cutoff**, **Choke**, **One-Shot**, and **Reverse**, plus **Edit Pad →**. |
| **Pad Editor** | Full per-pad sound-design view with pad selector (`<` / `>`, dropdown, **Audition**, **Load WAV...**, **Reset Pad**), large interactive **Waveform** canvas with draggable Start/End trim handles, **AHDSR** envelope curve canvas + sliders, **One-Shot** / **Reverse** / **Mute** / **Solo** toggles, **Tune** / **Fine**, **Filter** (`LP` / `HP` / `BP`, cutoff, resonance), **Gain**, **Pan**, **Drive**, **Vel Sens**, **Choke Group** (`None`, `CH1–CH4`), and **MIDI Note**. |
| **Bus FX** | Kit-wide stereo bus processor: **Gain**, **Pan**, **Drive**, **Tone Tilt**, **Glue Comp**, **Room Mix**, **Soft Limiter** toggle and **Threshold** (with live gain-reduction readout), **Velocity Curve** (`Linear`, `Soft`, `Hard`, `Fixed`), and an idle-gated stereo **Waveform / Spectrum** analyzer (1024-point Hann FFT). |
| **Unmapped / Map** | Filterable review table (**Needs Review** / **All Files**) listing clean sample display names, inferred category, match confidence badge (**High**, **Medium**, **Ambiguous**, **Unrecognized**), **Audition** button, and **Assign to Pad** selector (`Ignore` or `Pad 1–32`). Also includes **Import Kit Folder...** and **Restore Built-In Kit**. |

### Importing custom one-shot folders

Click **Import Kit Folder...** (or drag and drop a local folder directly onto the KINETIK window) to populate a kit from your own royalty-free one-shot collection (`KitImporter`):

- **Safe scanning bounds**: Recursively scans up to depth `6` and `2,000` files, capping individual decoded files at `32 MiB`. Canonical paths must remain inside the selected root folder; symlinks escaping the root are ignored.
- **Supported formats & automatic filtering**: Accepts `.wav`, `.flac`, `.ogg`, `.aif`, and `.aiff`. Automatically skips OS/metadata files (`.DS_Store`, `Thumbs.db`, `desktop.ini`, `._*`), MIDI files (`.mid`/`.midi`), and loop or tempo-tagged assets (such as files or folders containing `loop`/`loops` or BPM labels).
- **Automatic role mapping & clean naming**: Combines filename tokens and parent subfolder context to classify samples across `Kick`, `808 Sub`, `Snare`, `Clap`, `Closed HH`, `Open HH`, `Crash`, `Ride`, `Tom`, `Rim`, `Perc`, and `FX`. Generates clean display names (preserving musical note labels such as `D` or `G#` where present) and applies natural numeric sorting (`Kick 1`, `Kick 2`, ..., `Kick 10`).
- **Per-pad variant dropdowns & fallbacks**: When multiple one-shots match the same role, they populate the pad's `variants[]` list so you can audition and switch alternates immediately using the dropdown directly above each pad button. Core Bank A slots with no match retain their built-in synthesized fallback sound and display a subtle fallback badge (`isFallbackDefault = true`).
- **Warning banner & manual review**: Whenever an imported folder has ambiguous/unrecognized files or missing core pads, an amber **warning banner** appears directly below the top bar summarizing the findings with **Review & Assign** (jumps to **Unmapped / Map**) and **X** (dismiss). Assigning any item to `Pad 1–32` via **Assign to Pad** appends it to that pad's variant dropdown, selects it immediately, clears any fallback badge, and triggers an asynchronous sample reload.
- **Drag-and-drop**: Drop an entire folder anywhere on KINETIK to run kit import, or drop a single supported audio file directly onto any pad button to append and select it on that pad (also available via the pad's right-click menu or **+ Load WAV...** in the variant dropdown).

## 2-bank 32-pad layout

Bank A and Bank B follow a bottom-to-top MPC layout mapped to sequential MIDI notes (`36–67`) by default. Pad key labels match the left side of a QWERTY keyboard:

- **Top row** (`12–15`): `1` `2` `3` `4`
- **Upper-mid row** (`8–11`): `Q` `W` `E` `R`
- **Lower-mid row** (`4–7`): `A` `S` `D` `F`
- **Bottom row** (`0–3`): `Z` `X` `C` `V`

| Bank A Pad | MIDI | Key | Role | Choke | Bank B Pad | MIDI | Key | Role | Choke |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | 36 | `Z` | **Kick** | — | 16 | 52 | `Z` | **Tom Low** | — |
| 1 | 37 | `X` | **Snare** | — | 17 | 53 | `X` | **Tom Mid** | — |
| 2 | 38 | `C` | **Clap** | — | 18 | 54 | `C` | **Tom High** | — |
| 3 | 39 | `V` | **808 Sub** | **CH2** | 19 | 55 | `V` | **808 Alt** | **CH2** |
| 4 | 40 | `A` | **Closed HH** | **CH1** | 20 | 56 | `A` | **Clap Alt** | — |
| 5 | 41 | `S` | **Open HH** | **CH1** | 21 | 57 | `S` | **Open HH Alt** | **CH1** |
| 6 | 42 | `D` | **Perc 1** | — | 22 | 58 | `D` | **Perc 3** | — |
| 7 | 43 | `F` | **Perc 2** | — | 23 | 59 | `F` | **Perc 4** | — |
| 8 | 44 | `Q` | **Crash** | — | 24 | 60 | `Q` | **Crash Alt** | — |
| 9 | 45 | `W` | **Ride** | — | 25 | 61 | `W` | **Ride Alt** | — |
| 10 | 46 | `E` | **FX 1** | — | 26 | 62 | `E` | **FX 3** | — |
| 11 | 47 | `R` | **FX 2** | — | 27 | 63 | `R` | **FX 4** | — |
| 12 | 48 | `1` | **Rim** | — | 28 | 64 | `1` | **Rim Alt** | — |
| 13 | 49 | `2` | **Kick Alt** | — | 29 | 65 | `2` | **Custom 1** | — |
| 14 | 50 | `3` | **Snare Alt** | — | 30 | 66 | `3` | **Custom 2** | — |
| 15 | 51 | `4` | **Alt HH** | **CH1** | 31 | 67 | `4` | **Custom 3** | — |

## Input parity and export

- **Velocity-sensitive UI pads**: Vertical click position sets velocity smoothly from `1` (bottom edge) to `127` (top edge). Live pad hits animate with an amber glow and peak bar read from `EngineTelemetry::padLevels` at `30 Hz` (idle-gated when silent). Right-click any pad for **Audition**, **Choke Group** (`None` / `CH1–CH4`), **Mute**, **Solo**, **Load Custom WAV...**, and **Reset Pad to Default**.
- **Laptop keyboard & Typing Piano**: When KINETIK is focused, `1234` / `QWER` / `ASDF` / `ZXCV` trigger the active bank's 16 pads directly using leak-free `{ keyCode, midiPitch }` held-key tracking (preventing stuck notes on focus loss or bank switch). Press `[` or `]` to toggle between Bank A and Bank B, `Space` for transport shortcut forwarding, and `Escape` for panic/silence. Musika's global **Typing Piano** (`Ctrl+T`) also routes to KINETIK while its window is focused.
- **MIDI controller & Piano Roll**: External USB MIDI controllers and Piano Roll notes trigger pads by matching each pad's configurable `midiNote` (`0–127`, defaulting to `36–67`).
- **Offline WAV export parity**: `WavExport` instantiates an independent offline KINETIK processor at the chosen export sample rate (`44.1 kHz` or `48 kHz`) and loads/synthesizes the full 32-pad `PadAudioSet` synchronously before rendering through the Master mix to the final clip boundary.

## Signal flow and routing

```mermaid
flowchart LR
    Input["MIDI, Piano Roll, Pads & Keyboard"] --> Voices["Pre-allocated 64-Voice Pool (Max 8/Pad, CH1-CH4 Choke)"]
    Pool["Shared SampleBankCache (32-Pad PadAudioSet)"] -.->|"Wait-free pointer swap"| Voices
    Voices --> PadProc["Per-Pad Resampler (Unity Fast Path / Linear), Trim & Reverse"]
    PadProc --> Filter["TPT SVF (LP / HP / BP) & Pad Drive"]
    Filter --> Env["Control-Rate AHDSR (32-Frame) + Velocity Curve"]
    Env --> Pan["Per-Pad Gain, Pan, Mute/Solo"]
    Pan --> Sum["Stereo Kit Bus Sum"]
    Sum --> BusDrive["Bus Drive & Tone Tilt"]
    BusDrive --> Glue["Glue Compressor"]
    Glue --> Room["Hadamard Stereo Room Reverb"]
    Room --> BusGain["Bus Gain & Pan"]
    BusGain --> Limiter["Soft Limiter"]
    Limiter --> Mixer["Musika Mixer"]
    Limiter -.-> Scope["ScopeRingBuffer (4096) & EngineTelemetry"]
```

All voice structs, scratch buffers, and Hadamard stereo room delay lines are pre-allocated in `Engine::prepare()` with `juce::ScopedNoDenormals`. No heap allocations or locks occur during `Engine::render()`.

### Patch parameters and ranges

All defaults and bounds match `src/kinetik/Patch.h` and `sanitize()` in `src/kinetik/Patch.cpp` (`patchSchemaVersion = 14`).

| Section | Parameter | Range | Default |
| --- | --- | --- | --- |
| **Kit** | `activeBank` | `0–1` (`Bank A` / `Bank B`) | `0` (`Bank A`) |
| **Kit** | `velocityCurve` | `Linear`, `Soft`, `Hard`, `Fixed` | `Linear` (per factory kit) |
| **Pad Routing** | `midiNote` / `chokeGroup` | `0–127` / `0–4` (`None`, `CH1–CH4`) | `36 + padIndex` / per pad |
| **Pad Trim & Play** | `startNorm` / `endNorm` / `reverse` / `oneShot` | `0.00–0.99` / `0.01–1.00` / On/Off / On/Off | `0.00` / `1.00` / Off / On |
| **Pad Level & Pitch** | `gain` / `pan` / `tuneSemitones` / `fineCents` | `0.0–2.0` linear / `-1.0..+1.0` / `-24..+24 st` / `-100..+100 ct` | `1.0` (per pad) / `0.0` (per pad) / `0.0 st` / `0.0 ct` |
| **Pad AHDSR** | `attackMs` / `holdMs` / `decayMs` / `sustain` / `releaseMs` | A `0.1–2000 ms`, H `0–2000 ms`, D `5–8000 ms`, S `0.0–1.0`, R `2–4000 ms` | `0.5 ms` / `0.0 ms` / `450.0 ms` (per pad) / `0.0` / `40.0 ms` |
| **Pad Filter** | `filterEnabled` / `filterType` / `filterCutoffHz` / `filterReso` | On/Off / `LP`, `HP`, `BP` / `20–20,000 Hz` / `0.0–0.95` | Off / `LP` / `16,000 Hz` (per pad) / `0.10` |
| **Pad Dynamics** | `drive` / `velocitySensitivity` / `muted` / `solo` | `0.0–1.0` / `0.0–1.0` / On/Off / On/Off | `0.0` (per pad) / `0.85` / Off / Off |
| **Bus FX** | `gain` / `pan` / `drive` / `toneTilt` | `0.0–1.5` linear / `-1.0..+1.0` / `0.0–1.0` / `-1.0..+1.0` | `0.85` / `0.0` / `0.12` / `0.0` |
| **Bus FX** | `glueComp` / `roomMix` | `0.0–1.0` / `0.0–0.8` | `0.20` / `0.18` |
| **Bus Limiter** | `limiterEnabled` / `limiterThresholdDb` | On/Off / `-24.0..0.0 dBFS` | On / `-2.0 dBFS` |

Factory kits adjust specific bus and pad defaults as described above (for example, `Kinetic Analog` bus drive `0.14` / glue `0.22`, `Tight Punch` bus drive `0.20` / glue `0.34` / room `0.12` / limiter `-1.5 dBFS`, and `Deep Sub` bus drive `0.18` / tilt `-0.18` / glue `0.26` / room `0.22` / limiter `-2.5 dBFS`).

## 64-voice real-time contract

- **Voice pool & choke groups**: Fixed pool of `64` voices (`maxVoices = 64`) managed with intrusive active/free index lists and a per-pad polyphony cap of `8` voices (`maxVoicesPerPad = 8`). Choke groups `CH1–CH4` smoothly silence sibling voices in the same group with a `4 ms` exponential fade (`kChokeFadeSec = 0.004 s`) — by default `Closed HH`, `Open HH`, and `Alt HH` share `CH1`, while `808 Sub` and `808 Alt` share `CH2`.
- **Smart voice stealing & de-click**: When all `64` voices are busy, voice stealing applies a `2 ms` de-click fade (`kStealFadeSec = 0.002 s`), prioritizing releasing voices first, then pads exceeding the `8`-voice cap, then the quietest active voice.
- **CPU efficiency**: Unity-pitch playback bypasses interpolation via a direct fast path; pitched playback uses linear interpolation. TPT state-variable filters and AHDSR envelopes update at a `32`-frame control rate (`kControlRateFrames = 32`). Voices remaining below `1e-5` amplitude for `64` consecutive frames (`kSilentCullFrames = 64`) auto-cull cleanly, and silent blocks bypass the stereo bus FX rack.
- **Shared `SampleBankCache` & zero-allocation swaps**: `SampleBankCache` deduplicates `std::shared_ptr<const DecodedSample>` entries across all KINETIK instances by canonical path or built-in ID plus sample rate, resampling once at load time via `LagrangeInterpolator`. Background folder reloads run on a cancellable `std::jthread`, and `Engine::setAudioSet()` publishes the new 32-pad `PadAudioSet` wait-free to the audio thread with deferred non-RT reclamation once active voices finish referencing superseded sets.
- **Telemetry & analyzer**: Lock-free `EngineTelemetry` atomics expose active voices, peak voices, peak L/R levels, shared sample pool bytes (`sampleMemoryBytes`), last triggered pad, last choke group, voices stolen, render CPU microseconds, limiter gain reduction (dBFS), and per-pad levels (`padLevels[32]`). `ScopeRingBuffer` stores `4,096` stereo frames lock-free for the Bus FX **Waveform / Spectrum** scope.
- **Project schema v14**: Projects containing any `ProcessorKind::kinetik` (`11`) channel save at **schema v14** (`kinetik::patchSchemaVersion = 14`), persisting kit metadata, pad settings, variant lists, selected variant indices, bus FX, and `unmappedItems`. Projects without KINETIK channels continue to save as **`<= v13`**.
