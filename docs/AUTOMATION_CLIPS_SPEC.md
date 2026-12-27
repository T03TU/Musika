# Automation Clips Specification

Musika's Automation Clips provide pattern-independent envelope/LFO modulation across audio, instrument, effect, and transport parameters (`src/engine/AutomationClip.h/.cpp`, `src/ui/AutomationClipEditor.h/.cpp`, `src/ui/PlaylistComponent.h/.cpp`).

## Architecture & Signal Flow

```mermaid
flowchart LR
    Spline["Raw Spline (11 CurveTypes)"] --> Combiner["Built-In LFO Combiner (Multiply / Add)"]
    Combiner --> Scaler["Affine MIN/MAX Scaler"]
    Scaler --> Formula["1-to-N Formula Bytecode (max 128 links, 64 ops)"]
    Formula --> Dezip["Per-Link De-zipper (exponential slew)"]
    Dezip --> Domains["9 Target Domains (Sequencer 32-frame sub-blocks)"]
    Scaler --> Telemetry["30 Hz UI Telemetry & Live Arcs"]
```

- **9 `AutomationDomain` Targets (`src/engine/AutomationClip.h`)**: `channel` (`Gain`, `Pan`, `Mute`), `sampler` (`Pitch`, `Start Offset`, `Filter Cutoff`, `Filter Resonance`, `Stretch Mul`, `Stretch Pitch Cents`), `hexion` (global `Volume`/`Pan`/`Pitch`/`X`/`Y`, `Filter 1–3`, `Chorus`/`Delay 1–3`/`Reverb`), `bus` (`Volume`, `Pan`, `Stereo Sep`, `Mute`, `Send`), `busEffect` (`Mix`, `Bypass`, `Param 0–15`), `vst3Instrument`, `vst3Effect`, `audioClip` (`Volume`, `Pan`, `Mute`), and `transportBpm` (`20–300 BPM` normalized `0–1`).
- **Evaluation Cadence (`src/engine/Sequencer.cpp`)**: Evaluates in `automationControlFrames = 32` sample sub-blocks during both real-time playback and offline rendering (`WavExport`).

## Generator Channels & Note-Gate Triggering

- **Channel Rack (`ProcessorKind::automation`)**: Appears under `All` and `Automation` filters with an inline mini-spline preview (plus Piano Roll note bars when notes exist) and **Place in Playlist** / drag-to-Playlist (`musika-automation:`).
- **Note-Gate Triggering**: Piano Roll notes and live MIDI trigger up to `MixBlock::maxAutomationVoices = 64` note-gate voices (`SamplerChannel::automation`). Playback speed transposes around `AutomationClipData::rootNote` (`exp2((midiNote - rootNote) / 12) * timeMult`; e.g., with default `rootNote = 60` displayed as `C5` in the editor: `48`/`C4` = `0.5x`, `60`/`C5` = `1.0x`, `72`/`C6` = `2.0x`).
- **Loop Sustain**: When `loopStartTick >= 0` and `loopEndTick > loopStartTick`, held note-gate voices wrap modulo `(loopEndTick - loopStartTick)` once reaching `loopEndTick`.

## Inline Playlist Automation Clip Editor

- **`ClipFocus` Layering (`PlaylistComponent`)**: Header selector switches hit-test/drawing priority between `Audio`, `Automation`, and `Pattern` clips.
- **Drawing & Zoom**: Toggle **STEP** (`stepMode`, with `Shift`+right-click/drag inserting `Hold` steps) or **SLIDE** (`slideMode`) to paint/reshape nodes directly on Playlist clips. `Ctrl+Drag` on the ruler defines a time selection (**Tools → Clear time selection**, or right-click/double-click ruler to clear); **Home** fits the selected automation clip horizontally.
- **11 `CurveType` Modes**: `Single Curve`, `Double Curve`, `Alt Single Curve`, `Alt Double Curve`, `Hold`, `Stairs`, `Smooth Stairs`, `Pulse`, `Wave`, `Half Sine`, and `Smooth`. Drag midpoint handles to bend segment tension (`[-1.0, +1.0]`; double-click or **Reset tension** restores `0.0`).
- **Node & Clip Editing**: `Ctrl+Drag` draws a multi-node marquee (`Shift` toggles nodes; `Delete`/`Backspace` removes selected nodes, keeping at least 2 nodes). Drag modifiers: `Shift` locks horizontal tick, `Ctrl` locks vertical value, `Alt` bypasses grid snap. Clip header menus expose **Open Channel Settings...**, **Duplicate after clip**, **Split at cursor**, **Make Unique** (cloning spline/LFO/metadata while clearing `targets`), and **Delete**. Audio clip menus provide **Automate → Volume / Panning**.

## Floating Automation Clip Window (`AutomationClipEditor`)

- **Channel & Output Scaling**: Header provides `ON` LED toggle, 11-colour swatch, editable clip name (up to 64 chars), and `ROOT NOTE` spinner (`0–127`, default `60` / `C5` editor label). Module 1 scales the combined signal via affine `MIN` (`0–100%`), `MAX` (`0–100%`), and `TIME` (`0.25x–4.00x`).
- **Built-In LFO**: Tempo-synced LFO with `LFO` toggle, `Multiply` / `Add` `LfoCombinerMode` (`raw * (1 + lfo * lvl)` vs. `raw + lfo * lvl * 0.5`), and 5 knobs: `SPD` (`0.25–16.0` cyc/bt), `TENS` (`-1..+1`), `AK` skew (`-100%..+100%`), `NW` pulse width (`8%..92%`), and `LVL` (`-100%..+100%`).
- **Telemetry & Options DSP Tools**: Live 4-stage meters (`RAW SPLINE`, `LFO SIGNAL`, `COMBINED`, `SCALED`), **Options** menu, and 7 quick pills: **Copy state**, **Paste state**, **Flip vertically**, **Scale levels...** (`Multiply 0–4x`, `Offset -1..+1`, `Center 0–1`), **Normalize levels**, **Decimate points...** (Ramer-Douglas-Peucker, epsilon `0.001–0.25`), **Smooth up**, **Create sequence...** (`1–64` steps, `0.05–0.99` gate, `Pulse`/`Saw Down`/`Saw Up`/`Triangle`/`Gate`), and **Analyze audio file...**.
- **1-to-N Target Links & Formula Compiler**: Up to `maxAutomationTargets = 128` links per clip. Each link compiles an `AutomationFormulaBytecode` RPN program (`maxExprLength = 256`, `maxDepth = 32`, `maxOps = 64`, stack depth `64`; `Input`, `Pi`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `abs`, `sqrt`, `exp`, `ln`/`log`, `log10`, `floor`/`int`, `ceil`, `round`, `frac`, `tension`, `min`, `max`, `clamp`, `if`) with 6 presets, live 2D transfer plot, and per-link `smoothingMs` de-zipper (`0–250 ms` UI slider; `0–5000 ms` engine clamp). Link controls: **Locate** (750 ms amber flash), **Animate**, **Convert to Events** (bakes into Pattern CC events), and **Select in Playlist**.

## Creation Workflows, Initialized Controls & Teardown

- **Creation & Linking**: Right-click native knobs/faders/switches or global **BPM** for **Create automation clip** / **Link to existing automation clip** (`AutomationUiHelper`), or use **Tools → Last tweaked** (via `HostedProcessor::ParameterListener`) for VST3 parameters, or Browser **Current project → Generators / Effects** parameter trees. Linked UI controls draw 30 Hz live modulation arcs.
- **Initialized Controls**: Baseline parameter locks (`maxInitializedControls = 1024`) apply before clip evaluation and appear in Browser **Current project → Patterns → Initialized controls** (with per-item delete / clear all). Toggled globally via **Settings → Workspace** (`Auto-initialize controls when creating or linking automation`, `workspace.xml` `autoInitializeControls`).
- **Cleanup, Persistence & Export**: Deleting channels/clips/buses invokes `Sequencer::syncAutomationSnapshotAtomics()` to purge targets, de-zippers, telemetry, and active voices with zero ghosting. Projects with automation save as JSON **schema v11** (or `<= v10` when unused). 24-bit `WavExport` matches playback sample-accurately, instantiating offline Hexion/effect runtimes even if bypassed when targeted by automation or initialized controls. Shutdown dismisses active file choosers and floating sub-windows cleanly.

## Window Chrome & Live Theme Sync

`AutomationClipWindow` derives from `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`) and attach/detach subwindow hosting (title-bar **Detach** `↗` / **Attach** `↙` button or double-click). `AutomationClipEditor::applyTheme(const WorkspaceTheme&)` updates chrome, knobs, LEDs, spline canvas, target list, and open sub-dialogs via `workspace::PluginColours` across all 9 presets (including light-mode **Daylight Studio**) and custom overrides—with zero DSP or runtime performance changes. User-assigned clip swatch colours (`flClipPalette`) remain user-controlled while surrounding UI chrome tracks the active theme. Sub-dialogs (`MappingFormulaWindow` and `OptionPromptWindow`) also use custom non-OS `30 px` title bars synced to the active theme. See [Workspace UI specification](WORKSPACE_UI_SPEC.md).
