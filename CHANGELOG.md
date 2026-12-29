# Changelog

## Unreleased

### Active Lane Indicators, Playlist Lane Colors & Channel Rack Solo

- Added **Active Lane Indicators** during Play: vertical LED light bars on the left edge of **Channel Rack** rows (instrument, sampler, and automation channels) and on the right edge of **Playlist** lane headers (`headerWidth` unchanged at `108 px`). Indicators are driven by lock-free `Sequencer::channelMeter()` and `Sequencer::laneMeter()` atomics (`~140 ms` decay) with quantized dirty-rect repaints (`refreshActivityMeters()`), blinking in sync with pattern triggers, audio playback, and active automation strictly during **Play** (zeroed when stopped; muted rows do not blink).
- Added **Playlist Lane Color Customization**: right-clicking a Playlist lane header opens **Rename lane...**, **Change color...** (opening `showLaneColourDialog()` with the 18 `channelColourSwatches`, **Auto** reset, and a live preview pill), and **Reset color** (double-click keeps quick rename). Custom colours tint the lane header, row body, and right-edge indicator bar, support full undo/redo via `ProjectHistory`, and persist in optional `laneColours` JSON under **schema v15** (only bumped when at least one custom lane colour is set).
- Added **Channel Rack Solo Toggle**: right-clicking a channel's checkmark (`audible`) solos that channel (muting every other channel across all filters); right-clicking the same checkmark again unmutes every other channel unconditionally (single atomic undo step). Mute automation remains accessible via **`Shift+Right-Click`** on the checkmark and **`Automate Mute...`** in the channel `...` / right-click menu.

### Startup Loading Screen

- Added a native C++20 / JUCE desktop startup loading screen (`StartupSplashComponent` and `StartupSplashWindow` in `src/ui/StartupSplash.h/.cpp`) adapted from the studio splash card design with zero web/browser dependencies (`JUCE_WEB_BROWSER=0`). Features a centered `560 × 360 px` rounded card with soft transparent drop shadow, 3 tapered harmonic sine waves, a `v<MUSIKA_VERSION> • 32-bit float DSP` pill badge, pulsing `BOOT`/`READY` status LED, theme-recolored `assets/musika.png` icon with breathing halo and rotating ring shimmer (plus vector fallback for headless tests), tracked `MUSIKA` wordmark, and smooth ease-out progress bar with shimmer sweep.
- Added `resolveSplashColours()`, `recolourSplashIcon()`, and `loadStartupConfig()` so the loading screen adapts automatically from frame 1 to all 9 workspace theme presets (including light-mode **Daylight Studio**) and custom `ThemeOverrides` (colour overrides, contrast, and corner radius) persisted in `workspace.xml`.
- Converted application startup in `src/Main.cpp` and `MainWindow` / `MainContentComponent` into a cancellable staged boot sequence reporting truthful milestones (`AudioEngine`, workspace preferences, VST3 plugin catalog, background `std::jthread` sample library scan, workspace UI, routing/MIDI, and optional CLI `.musika` project open) while keeping `--scan-vst3` and `--register-file-types` completely headless. Eliminated pre-existing duplicate audio device initialization by passing `<DEVICESETUP>` XML directly into `AudioEngine::initialise()`.
- Added Catch2 unit tests in `tests/StartupSplashTests.cpp` (`[startup][splash]`), added [STARTUP_SPLASH_SPEC.md](docs/STARTUP_SPLASH_SPEC.md), and updated [WORKSPACE_UI_SPEC.md](docs/WORKSPACE_UI_SPEC.md), [USER_GUIDE.md](docs/USER_GUIDE.md), [SMOKE_TEST_CHECKLIST.md](docs/SMOKE_TEST_CHECKLIST.md), and [README.md](README.md).

### Universal Looper & Timeline Autoscroller

- Added lock-free **Universal Looper** support in `Sequencer` (`src/engine/Sequencer.h/.cpp`) using atomic state and a writer-release/reader-acquire seqlock (`loopRangeSeq`) with sub-block clamping so pattern, audio, and automation clips never straddle wrap boundaries. Both **Pattern mode** (`[0, patternEnd)`) and **Song mode** (`[0, songEnd)`) loop by default, with clean MIDI note-off/panic, `staticAutomationValid` reset, clip filter reset, and metronome phase resync on wrap.
- Added Playlist ruler loop-range selection (`Ctrl + Left-drag` on `timeSelection` with **Alt** snap bypass, horizontal edge auto-scrolling, dimmed highlight when looping is disabled, and crisp ruler edge ticks) via `PlaylistComponent::onTimeSelectionChanged`. Ranges are session-only (cleared on project load/new, no schema bump from **v14**), clamp to `patternEnd` in Pattern mode, preserve `beyondSongEnd` parking when no range is set, and jump immediately to `loopStart` when starting/seeking past `loopEnd` with a range active.
- Added safety guards ensuring offline WAV export (`setRenderMode(true)`) never loops, Song-mode audio recording suppresses auto-looping, and Pattern-mode MIDI overdub recording accumulates `recordingLoopOffset += (loopEnd - loopStart)`.
- Updated **Ctrl + D** (`Shortcut::deselectNotes`, **"Deselect / Clear loop"**) precedence to clear Piano Roll note selection → Playlist loop range → Playlist selected clips (alongside ruler right-click/double-click and **Tools → Clear time selection**).
- Added header-only **Timeline Autoscroller** (`src/ui/TimelineAutoScroller.h`) supporting **Off** (`0`), **Page turn** (`1`, default), and **Continuous** (`2`, `35%` anchor) modes across the **Playlist** (Song mode), **Piano Roll** (Pattern mode), and multi-bar **Channel Rack** (Pattern mode), yielding to active user drags and edits.
- Added **Loop** (`loopButton`) and **Auto-scroll** (`autoScrollButton`, left-click toggles Off/last active, right-click opens mode menu) controls to the **Transport** ribbon section (`298 / 330 px`, all 6 buttons ordered left-to-right: **Play**, **Stop**, **Loop**, **Record**, **Pattern/Song**, **Auto-scroll**, with the **Output volume** knob pinned far right) and persisted `loopEnabled` and `autoScrollMode` in `workspace.xml`. Added [LOOPER_AUTOSCROLL_SPEC.md](docs/LOOPER_AUTOSCROLL_SPEC.md) and updated [WORKSPACE_UI_SPEC.md](docs/WORKSPACE_UI_SPEC.md), [USER_GUIDE.md](docs/USER_GUIDE.md), and [SMOKE_TEST_CHECKLIST.md](docs/SMOKE_TEST_CHECKLIST.md).
- Refined **Universal Looper** wrap precision and added **Ctrl+Scroll** zooming: selecting a Playlist ruler loop range moves the playback start marker and seek position to `loopStart` (preserving Song/Pattern mode when `loopStart < patternEnd`), loop wraps reset to exact `loop.start` with zero overshoot carry and break cleanly out of mid-block wraps before stale Song pattern cursors run (preventing skipped first notes) while proactively prefetching streamed audio clips near `loop.start` (`~2 s` lookahead), and `Ctrl + Scroll Up/Down` zooms horizontally and vertically together around the cursor in both **Playlist** (`pixelsPerBar` `24–420`, `laneHeight` `28–140`) and **Piano Roll** (`pixelsPerBeat` `28–420`, `rowHeight` `10–42`).

### Plugin Subwindows, Custom Title Bars & Live Theming

- Added `PluginWindowHost`, `PluginWindowFrame`, and `ExternalPluginWindow` (`src/ui/PluginWindowFrame.h/.cpp`) giving all native plugin/effect editors (**Hexion**, **OCTAFORM**, **KINETIK**, **Channel Sampler**, **Automation Clip**, and built-in **Effects**) and hosted VST3 plugins a unified custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`, `WorkspaceTheme::pluginTitleBarHeight = 30`), a `1 px` focus border, and zero-teardown **Detach** (`↗`) / **Attach** (`↙`) hosting (button or title-bar double-click).
- Implemented Win32 `GWLP_HWNDPARENT` owned borderless subwindow hosting (clearing `WS_EX_APPWINDOW` while attached) clamped to `MainWindow`'s workspace bounds with 8-slot cascading placement and automatic move/reclamp on `MainWindow` move, resize, fullscreen, and ribbon layout changes—eliminating extra taskbar entries and VST3 airspace punch-through. Updated `musika::plugins::PluginWindow` to default to `useNativeTitleBar = false`, and converted `MappingFormulaWindow` / `OptionPromptWindow` to custom non-OS `30 px` title bars. Non-plugin utility windows (`TempoTapperWindow`, `ChannelCustomizeDialog`, `Settings`, `About`) retain their existing title bars for now.
- Added semantic `workspace::PluginColours` and `resolvePluginColours()` in `src/ui/WorkspaceTheme.h` and live `pluginWindowHost.applyTheme(theme)` propagation in `applyWorkspaceTheme()`, updating every native plugin UI live across all 9 presets (including light-mode **Daylight Studio**) and custom `ThemeOverrides`. Automation Clip user swatch colours (`flClipPalette`) stay user-controlled.
- **Zero DSP / runtime performance changes**: all edits are strictly UI chrome, window hosting, and theme colour updates.

### KINETIK Drum Kit Plugin

- Added **KINETIK** (`ProcessorKind::kinetik = 11`, `src/kinetik/{Patch,KitImporter,SampleBank,Engine}.{h,cpp}`, `src/ui/KinetikEditor.{h,cpp}`), a native 64-voice, 2-bank (32-pad) drum kit plugin with 3 built-in synthesized starter kits (**Kinetic Analog**, **Tight Punch**, **Deep Sub**).
- Added custom royalty-free one-shot folder import (`KitImporter`) with safety bounds (depth `<= 6`, `<= 2,000` files, `<= 32 MiB`/file, canonical root containment), `.wav`/`.flac`/`.ogg`/`.aif`/`.aiff` support, loop/BPM/metadata filtering, automatic role classification from filename and subfolder context, natural numeric sorting, fallback defaults for unmatched core pads, and `reassignIssueToPad()`.
- Added shared `SampleBankCache` (deduplicating decoded samples across instances with load-time `LagrangeInterpolator` resampling and cancellable `std::jthread` async reloading) and a zero-allocation, lock-free 64-voice `Engine` (`8`/pad cap, `CH1–CH4` `4 ms` exponential choke, `2 ms` de-click steal, unity-pitch fast path, 32-frame TPT SVF & AHDSR, silent-voice auto-cull, silent-block FX bypass, Hadamard stereo room, glue comp, soft limiter, `4096`-frame `ScopeRingBuffer`, and `EngineTelemetry`).
- Added the 4-view `KinetikEditor` / `KinetikWindow` UI (**Pads**, **Pad Editor**, **Bus FX**, **Unmapped / Map**) featuring per-pad variant dropdowns above each velocity-sensitive pad button, conditional warning banner for reviewable imports, drag-and-drop WAV/folder loading, `500 ms` throttled **CPU / RAM / Active Voices** pill (with shared sample pool RAM and amber/coral thresholds), and `1234`/`QWER`/`ASDF`/`ZXCV` + `Ctrl+T` Typing Piano keyboard parity.
- Integrated KINETIK into the Browser (`PLUGINS → Generators`), Channel Rack (**+ Instrument**, **Replace**, **Duplicate**), `Sequencer`, offline `WavExport` (`44.1`/`48 kHz`), and backward-compatible project **schema v14** serialization (keeping `<= v13` when no channel uses KINETIK). Added [KINETIK_SPEC.md](docs/KINETIK_SPEC.md) and updated [README.md](README.md) and [USER_GUIDE.md](docs/USER_GUIDE.md).

### OCTAFORM Workstation & MIDI Import

- Added a live top-bar **Audio CPU / RAM / Active Voices** monitor pill in `OctaformEditor` (`readPerformance`, throttled `500 ms` polling via `processWorkingSet()` and `getCpuUsage()`, amber highlight at `≥ 70%` CPU or `≥ 24` voices, coral alert at `≥ 90%` CPU) alongside idle FFT/scope gating, coalesced auto-off note tracking, and leak-free case-insensitive QWERTY held-key tracking (`{ keyCode, midiPitch }`).
- Optimized OCTAFORM multi-key DSP CPU and memory usage (`src/octaform/Engine.cpp`, `src/octaform/Effects.cpp`): consolidated 64 per-voice waveguide vectors into a single contiguous `wgPool` allocation (`G0` `24 Hz` floor) and trimmed oversized FX lines (`~600 KB` saved per instance at `48 kHz`, `~1.30 MB` total), hoisted per-sample AHDSR `exp()` / pitch `exp2()` / SVF `tan()` / `Effects` limiter and filter math to chunk/block rate with deadband caching, reduced 9-drawbar organ trig to 1 `sin` + 1 `cos` recurrence, added trailing modal-partial pruning, `256`-frame silent releasing voice auto-cull, and a silent-block `Effects::processBlock()` fast path.
- Configured Musika to always open in **fullscreen mode** on startup (`MainWindow::setFullScreen(true)` after `centreWithSize(1300, 800)`), keeping the custom `32 px` title bar and its **Restore** button reachable to exit fullscreen.
- Added **OCTAFORM** (`ProcessorKind::octaform = 10`, `src/octaform/{Catalog,Patch,Effects,Engine}.{h,cpp}`, `src/ui/OctaformEditor.{h,cpp}`), a built-in zero-dependency physical-modeling GM1 workstation with **148 factory presets** (`128` GM1 melodic programs across 16 families, `8` Studio Drum Kits, and `12` 808 Sub presets).
- Implemented fixed real-time zero-allocation voice pools (`32` melodic voices with `4 ms` de-click steal, `32` drum voices across the complete 47-key GM1 percussion map `35–81` with `14 ms` `CH1–CH4` choke groups and stereo drum bus room/tape glue, and `1` mono bridged-T 808 voice with `4 ms` cut-itself fade and `90 Hz` sub-safe crossover), a toggleable **GM 11 kHz Cutout** RBJ notch filter, dual AHDSR envelopes (with Hold before Decay), master FX rack (Saturation, Chorus, Tempo Echo, Hadamard Concert Hall Reverb, Soft Limiter), lock-free `4096`-frame `ScopeRingBuffer`, and `EngineTelemetry` atomics.
- Added the 5-view `OctaformEditor` / `OctaformWindow` UI (**Workstation**, **GM1 Bank (128)**, **Drums & Percussion**, **808 Sub Lab**, **Architecture & Spec**) featuring a 4-mode analyzer (`Waveform`, 1024-pt FFT `Spectrum` with live amber **GM 11 kHz Cutout** curve, `Stereo`, `Vector`), 8 context-aware macro faders, 2-octave playable keyboard (with QWERTY mapping and Sustain), 6-lane 16-step drum sequencer with Swing and 6 genre presets, 16-step 808 sequencer with Slide and 4 genre presets, and **Send to Piano Roll** export helpers (`drumPatternToMidiNotes`, `sub808PatternToMidiNotes`).
- Integrated OCTAFORM into the Browser (`builtInGenerators`, procedural thumbnail), Channel Rack (`+ Instrument`, **Replace**, **Duplicate**, **Customize**), `Sequencer` (live/audition `0.24 s` auto-release, Color-Group Slide & Portamento, panic/recovery, tail retention), and offline `WavExport` parity.
- Added Standard MIDI File (`.mid`) import via **File → Import MIDI (.mid)...** (`src/storage/MidiImporter.{h,cpp}`) with strict safety bounds (`<= 16 MB`, `1–128` tracks, `<= 200,000` notes), tempo extraction (`20–400 BPM`), PPQ/SMPTE conversion to `960 PPQ`, FIFO overlapping-note pairing, `CC64` sustain extension, Ch.10 drum mapping (`35–81`), and single-undo `applyMidiImport()` creating OCTAFORM tracks in `patterns.front().data`.
- Added backward-compatible project **schema v13** serialization (`ProjectSerializer`, retaining `<= v12` when no channel uses OCTAFORM), added [OCTAFORM_SPEC.md](docs/OCTAFORM_SPEC.md), updated [README.md](README.md), [USER_GUIDE.md](docs/USER_GUIDE.md), and [SMOKE_TEST_CHECKLIST.md](docs/SMOKE_TEST_CHECKLIST.md), and added Catch2 unit tests in `tests/OctaformTests.cpp` and `tests/MidiImporterTests.cpp`.

### Performance & UI Responsiveness

- Added lock-free atomic live mix override tables (`liveBusMix`, `liveChannelMix`, and `hasLiveMixOverride`) in `Sequencer` (`src/engine/Sequencer.h/.cpp`) so Mixer fader/pan/stereo-width and Channel Rack/Inspector volume/pan drags apply immediately on the audio thread without rebuilding `PlaybackSnapshot`.
- Added a per-pattern compiled event cache (`PatternEventCache`, `std::shared_ptr<const std::vector<PlaybackEvent>>`) in `Sequencer` so unchanged patterns reuse sorted playback event vectors across snapshots, and added `activeAutomatedTargetCount` / `!hasAutomation` fast paths in `getAutomatedTargetValue()` and `evaluateAutomationSubBlock()`.
- Scoped `MainContentComponent::publishEdit()` (`EditKind::full`, `liveMix`, `liveParam`) in `src/ui/MainWindow.h/.cpp` and `MainWindowPlugins.cpp` so continuous knob and fader drags skip Browser tree rebuilds (`syncBrowser()`), deep `ProjectHistory::dirty()` comparisons, and unrelated Rack/Playlist refreshes, while coalescing non-mix live parameter publishes to the 30 Hz timer tick.
- Isolated Mixer strip peak meters into an opaque child `MixerComponent::Strip::MeterView` (`setOpaque(true)`) and marked `MixerComponent`, `Strip`, `StripContainer`, and `AudioMonitorComponent` opaque (`AudioMonitorComponent` also skips silent idle repaints) so 30 Hz meter updates and slider drags do not invalidate each other or ancestor panes.
- Replaced 30 Hz full-canvas transport repaints with cached button/label states and narrow playhead dirty-rect updates (`repaintPlayhead()`) in `ChannelRackComponent`, `PianoRollComponent`, and `PlaylistComponent`, guarded `repaintAllAutomationIndicators()` with `Project::hasActiveAutomation()`, and added clip-bounds viewport culling to `ChannelRackComponent::paint()` and `drawStepParameters()`.

### Pattern, Playlist, Channel Rack, Piano Roll & Transport Improvements

- Added **pattern deletion** (`Project::removePattern()`, `Project::countPatternClips()`, Top Ribbon **Delete** button, and Browser context menu **Delete pattern**) with Playlist clip cleanup (prompting for confirmation when clips reference the pattern), last-pattern protection, and `Ctrl+Z` undo/redo support.
- Removed the 16-bar pattern length limit (`maxPatternBars = 4096` matching `maxBars`), replaced the fixed `ChannelData::StepGrid` array with a dynamic `std::vector<std::uint8_t>` wrapper (`src/engine/Pattern.h/.cpp`), made the Top Ribbon **Pattern length** selector (`bars`) editable for arbitrary bar counts (presets `1, 2, 4, 8, 16, 32, 64` or any custom count `1–4096`), and updated `ProjectSerializer` for backward-compatible compact persistence.
- Fixed missing **Playlist** pattern note previews for patterns whose notes reside on Channel 5 or higher (`PlaylistComponent::paint()`), removing the 4-channel and 64-note rendering caps while adding horizontal viewport culling.
- Added **double-click pattern clip in Playlist** (`PlaylistComponent::onOpenPattern`) to select that pattern and open the **Channel Rack**.
- Added persistent per-mode transport start points (`Sequencer::songStartBeat`, `patternStartBeat`, `startPosition()`, and `resetToStartOfProject()`) with ruler anchor markers: clicking/scrubbing the ruler sets the playback start point across **Pause** and **Stop**, and double-clicking **Stop** (or pressing **Stop** while already stopped) resets the start point and playhead to `1:1` (`time = 0`).
- Added a **Channel switcher** `ComboBox` (`pianoChannelPicker`) directly in the **Piano Roll** toolbar (`MainWindowWorkspace.cpp`), kept synchronized across all channel add/remove/duplicate/replace/rename operations via `refreshChannelPickers()`.
- Added **Channel Rack row copy/paste** (`Ctrl+C` / `Ctrl+V` when the Channel Rack is active, plus **Copy pattern** / **Paste pattern** in the row menu), auto-extending target pattern bars when within Playlist bounds or clipping to fit while preserving the destination channel name, and selecting a row when clicking its step grid.
- Bound **Ctrl+D** to **Deselect notes** (`Shortcut::deselectNotes`) in the Piano Roll and moved **Duplicate notes** (`Shortcut::duplicateNotes`) to **Ctrl+B** in `src/ui/WorkspaceShortcuts.h`.
- Added **`Ctrl + Left-drag` marquee selection** in both the **Piano Roll** (`PianoRollComponent`) and the **Playlist** (`PlaylistComponent`). In the Piano Roll, `Ctrl + Left-drag` selects notes regardless of the active tool (including when starting on an existing note), and `Ctrl + Shift + Left-drag` adds to the selection while preserving `Ctrl + Alt + Click` ghost-channel switching. In the Playlist, `Ctrl + Left-drag` in the lanes area draws a marquee box to multi-select clips (`Ctrl + Shift + Left-drag` adds) without placing a new pattern clip, preserving `Ctrl + Drag` ruler time selection and automation-clip node marquee selection; multi-selected clips highlight, move together as a group, and delete together via `Delete` / `Backspace`.
- Added **Piano Roll Humanize** (`Score → Algorithmic Tools → Humanize`, `transforms::humanize()` in `src/engine/PianoRollTransforms.h`, `Transform::humanize` in `PianoRollComponent`, and the live-preview dialog panel with histogram/PDF curve and `Avg |Δ|` readout in `PianoRollTransformDialog.h`). Supports **Uniform**, **Triangular**, and **Quasi-normal** (Bates `n=3`) distributions, a deterministic seeded Mulberry32 PRNG with **Re-roll Seed**, beat-subdivision `Start Ref` (`1/4`–`1/32` beat at `960 PPQ`), independent **Range** and **Offset** controls for **Start Time**, **Duration**, and **Velocity**, selection scoping, and slide-note preservation.

## 0.8.0

*First downloadable GitHub release since `v0.6.0`; this installer also includes the `0.7.0` (File Settings, Autosave & Backups) and `0.6.1` (Hexion Performance & Stability) updates listed below.*

### Window Chrome, Modular Ribbon & Theme Customization

- Replaced the default OS title bar on `MainWindow` with a custom `32 px` theme-matched Musika title bar (`WorkspaceTheme::customTitleBarHeight`, `drawDocumentWindowTitleBar()`, `MusikaWindowButton` minimize/maximize/restore/close controls, a `2 px` top accent hairline, and a theme-aware dynamic brand logo via `MainContentComponent::updateHeaderLogo()` supporting both light and dark palettes).
- Added a **Ribbon Display Mode & Icon Density** switcher (`TitleBarRibbonButton` in the title bar and **Settings → Workspace**) supporting four ribbon display states (**Ribbon always visible**, **Auto-hide ribbon** with a `10 px` top reveal strip and hover expansion, **Floating ribbon** overlay, and **Hide ribbon**) and three proportional **Icon & UI Density** presets (**Compact** `0.82×`, **Default** `1.00×`, and **Comfortable** `1.22×`) backed by `WorkspaceIconButton::setIconScale()`.
- Replaced the static top bars and `headerBounds` strip with a modular, two-row draggable `TopRibbonComponent` (`src/ui/TopRibbonComponent.h/.cpp`) organizing controls into 10 uniform, titled sections (**Project**, **Pattern**, **Transport**, **Metronome**, **Tempo**, **Input**, **Monitor**, **Settings**, **Editors**, **Workspace**) with consistent vertical dividers, hover drag-grip dots, cross-row drag-and-drop reordering, and a right-click section context menu (`Rename section...`, `Hide section`, `Move to Top/Bottom Row`, `Show Section Headers`, `Reset Ribbon Layout`).
- Moved **MIDI Mappings...** (`midiMappings`) into the **Piano Roll** toolbar (`Pane::piano`) under **Score → Channel** alongside **Move Sequence...**, with `noteSelection` on the toolbar.
- Added a lock-free `8192`-sample `MonitorRingBuffer` in `AudioEngine` feeding a `30 Hz` **Global Audio Monitor** (`AudioMonitorComponent` in `src/ui/AudioMonitorComponent.h/.cpp`) with **Combined** (zero-crossing-stabilized oscilloscope + stereo RMS/peak/hold/clip bars), **Oscilloscope**, and **Stereo Meter** modes.
- Expanded `WorkspaceTheme` (`src/ui/WorkspaceTheme.h`) from 3 to 9 studio presets (**Slate**, **Midnight**, **Warm Studio**, **FL Carbon**, **Obsidian**, **Nordic Frost**, **Emerald Lab**, **Crimson Dark**, and **Daylight Studio**) and added `ThemeOverrides` (interactive `ColourSelector` swatches, hex inputs, and reset controls for **Accent**, **Background**, **Panel**, and **Audio**, plus **Surface Contrast** `0.50–1.50` and **Corner Roundness** `0–14 px`).
- Expanded **Settings → Workspace** (`WorkspaceSettingsPanel`) inside a scrollable viewport with theme override controls and per-section ribbon customization (visibility, custom naming, row assignment, and ordering) persisted under `<themeOverrides>` and `<ribbon>` in `workspace.xml` with backwards-compatible fallback, and fixed `FileSettingsPanel` to inherit the live `WorkspaceTheme` across all tabs.
- Added [WORKSPACE_UI_SPEC.md](https://github.com/T03TU/Musika/blob/v0.8.0/docs/WORKSPACE_UI_SPEC.md), updated [USER_GUIDE.md](https://github.com/T03TU/Musika/blob/v0.8.0/docs/USER_GUIDE.md) and the smoke-test checklist, and added Catch2 unit tests in [WorkspaceTests.cpp](https://github.com/T03TU/Musika/blob/v0.8.0/tests/WorkspaceTests.cpp).

### Piano Roll Upgrade, Algorithmic Score Tools & Stability Fixes

- Extended `MidiNoteEvent` (`src/engine/Pattern.h`) with `NoteFlags` (`slide`, `portamento`, `muted`), 16 **Color Groups** (`colorGroup`), and per-note `release`, `modX`, `modY`, and `finePitchSemi` attributes with optional, backward-compatible `ProjectSerializer` JSON persistence.
- Compacted the **Piano Roll** toolbar (`Pane::piano`) into `Draw`, `Select`, `Split`, `Snap`, `Zoom`, selection count, and four grouped dropdown menus (**Note**, **View**, **Insert**, **Score**); added `Paint`, `Drum Paint`, `Mute`, `Scrub`, and `Zoom` tools, vertical slice-line splitting, **Ghost Channels** (`Ctrl+Alt+Click` channel switching), **Scale Lock**, Slide triangles and dashed Bézier trajectory curves, piano-key audition, and a double-click **Note Properties** popover.
- Expanded `PianoNoteLane` from 2 modes to 6 (`Velocity`, `Note Pan`, `Release`, `Mod X`, `Mod Y`, `Fine Pitch`) with color-group-matched lollipop stems and formatted gutter readouts.
- Added parameterized algorithmic score transformers (`src/engine/PianoRollTransforms.h`) with live-preview `CallOutBox` parameter dialogs (`src/ui/PianoRollTransformDialog.h`, **Reset** / **Cancel** auto-revert / single-undo **Apply**) for **Quick Quantize**, **Arpeggiator**, **Strumizer**, **Chopper**, **Randomizer**, **Flip**, **Legato**, and **Limit to Scale**, plus keyboard note-nudging shortcuts (`Ctrl+Up/Down` ±1 octave, `Shift+Up/Down` ±1 semitone, `Ctrl+Left/Right` ±1 bar, `Shift+Left/Right` ±current snap).
- Implemented per-voice Color-Group-isolated **Slide** and **Portamento** interpolation across Sampler, Basic Synth, and **Hexion** (`HostedProcessor::slide()`), and routed Color Groups `1–16` to VST3 MIDI Channels `1–16` with `HostedProcessor::pitchBend()`.
- Fixed **Hexion** / VST3 stuck audition notes via `0.24 s` auto-release on `LiveMidiEvent::audition` voices in `Sequencer`, fixed **Basic Synth** live typing-keyboard silence in `initSamplerVoice()`, restricted chord stamping to empty grid spots so clicking/resizing/splitting existing notes never stamps chords, and fixed a use-after-free crash in `MainContentComponent::duplicateChannelById()` when duplicating Hexion, Basic Synth, or VST3 channels across `project.channels` reallocations.
- Added [PIANO_ROLL_SPEC.md](https://github.com/T03TU/Musika/blob/v0.8.0/docs/PIANO_ROLL_SPEC.md), updated [README.md](https://github.com/T03TU/Musika/blob/v0.8.0/README.md), [USER_GUIDE.md](https://github.com/T03TU/Musika/blob/v0.8.0/docs/USER_GUIDE.md), and the smoke-test checklist, and expanded Catch2 coverage in [ProjectSerializerTests.cpp](https://github.com/T03TU/Musika/blob/v0.8.0/tests/ProjectSerializerTests.cpp) and [PianoRollComponentTests.cpp](https://github.com/T03TU/Musika/blob/v0.8.0/tests/PianoRollComponentTests.cpp).

## 0.7.0

### File Settings, Autosave & Backups

- Added **Settings → File** (`FileSettingsPanel`, `SettingsPage::file`) persisted under `<fileSettings>` in `workspace.xml` (`storage::FileSettings`) with safe schema sanitization, backup configuration, out-of-process plugin scanner access (**Manage plugins...**), portable **User data folder** configuration, a 30-slot **Browser extra search folders** editor, 10 **External tools** slots, and a collapsible **Troubleshooting...** drawer.
- Implemented transport-aware **Autosave & Ring-Buffer Backups** (`storage::BackupScheduler`, `storage::BackupStore`): five autosave policies (`Never` 10-minute status reminder, `Rarely` 15m, `Occasionally` 10m default, `Regularly` 5m, and `Frequently` 5m + active-playback writes + pre-risky-operation snapshots before VST3 loads/scans), clean-project skip, playback I/O deferral flushed on transport stop, project-folder vs. global `<UserData>/Projects/Backup/` destination resolution, atomic `.tmp` writes via `ProjectSerializer::serialiseToMemory()` on a cleanly joined `std::jthread` worker, manual-save `(overwritten at HH-MM-SS)` snapshots, and pattern-safe FIFO pruning capped at `1–999` files (`Maximum`).
- Added one-click project recovery via **File → Revert to last backup** and **Browser → Current project → Backups**, listing timestamped snapshots newest-first for immediate reload.
- Added **User data folder** subtree provisioning (`storage::UserDataLayout`: `Audio/Recorded`, `Audio/Rendered`, `Projects/Backup`, `Projects/Templates`, `Presets`), configurable fallback wiring in `DirectoryManager::recordedAudioFolder()`, and Windows OneDrive / cloud-placeholder detection warnings (`isCloudSynced()`).
- Upgraded `DirectoryManager` and **Browser extra search folders** with a `30`-directory cap (`DirectoryManager::maxDirectories`), **Add folder...** / **Remove** controls (plus `Delete` key and row context menu), atomic `setDirectories()`, leaf-name alias fallback, missing-folder highlighting, and **Troubleshooting...** actions (**Reset browser cache** via `BrowserPanel::resetCaches()` and confirmation-guarded **Reset settings**).
- Added detached **External tools** CLI launching (`storage::ExternalTools`) supporting `Launch with path`, `Launch with file`, `Launch at startup`, and **Default editor**, with safe `CommandLineToArgvW` quoting (`CreateProcessW` on Windows) and **Open in audio editor** / **Open with** actions across the Browser, Playlist audio clips, and Channel Sampler.
- Added [FILE_SETTINGS_SPEC.md](docs/FILE_SETTINGS_SPEC.md), updated [USER_GUIDE.md](docs/USER_GUIDE.md) and [BROWSER_SPEC.md](docs/BROWSER_SPEC.md), and added Catch2 `[filesettings]` tests.

## 0.6.1

### Hexion Performance & Stability

- Rewrote Hexion's synthesis pipeline (`src/hexion/Engine.cpp`) into an event-chunked, voice-outer block DSP engine with `juce::ScopedNoDenormals` protection, 32-bit fixed-point wavetable phase accumulators, precomputed mipmap band slices, cached static (`key`/`velocity`/`unison`/`random`) and release-entry envelope terms, flat sustain plateau short-circuits, strided dynamic envelopes/LFOs, and shared unison trajectories when `Envelope spread` is zero.
- Optimized Hexion's per-voice filters and waveshaper (`src/hexion/Patch.h`, `src/hexion/Patch.cpp`, `src/hexion/Engine.cpp`) with hoisted topology/slope block loops, clamped Padé `[5/4]` `fastTanh()` saturation for Lime and Mango filters, `double`-precision biquad states, interpolated modulated filter coefficients, and a pre-baked 512-step spline waveshaper lookup table (`Patch::transferLut`).
- Replaced per-sample modulo half-band decimation and per-sample effects calls with a contiguous unrolled 6-tap FIR block decimator (skipping unused FX bus decimation) and block-based host-rate effects (`Effects::processBlock()` in `src/hexion/Effects.h` / `src/hexion/Effects.cpp`) featuring complex-phasor chorus oscillators, power-of-2 delay rings, and an immediate bypass fast-path.
- Tightened Hexion voice lifecycle and build tuning: `releaseLimit` now inspects active operators/filters only, FX-only patch revisions no longer reset active subvoices, silent releasing voices auto-cull after 256 host frames, voice stealing applies a short de-click decay, new/factory patch Draft defaults now use `2×` oversampling with `HQ Draft envelopes` off (preserving `8×` + HQ on for Render), and `MusikaCore` links `juce::juce_recommended_config_flags` for full Release optimization.

## 0.6.0

### Automation Clips

- Added pattern-independent **Automation Clip** generator channels (`ProcessorKind::automation`) in the Channel Rack with an **Automation** filter, inline mini-spline preview, Piano Roll note-gate triggering with pitch-transposed playback speed around `rootNote`, and 30 Hz live modulation arcs/indicators across Channel Rack, Mixer, Channel Sampler (`ChannelSamplerEditor`), Hexion (`HexionEditor`), and Effect Editor (`EffectEditor`) controls (`repaintAllAutomationIndicators()`).
- Added the inline **Playlist Automation Clip Editor** (`PlaylistComponent`) featuring **Clip focus** layering (`Audio` / `Automation` / `Pattern`), `STEP` (plus `Shift`+right-click/drag `Hold` steps) and `SLIDE` modes, `Ctrl+Drag` ruler time-selection scoping (and **Tools → Clear time selection**), `Home` clip-fit horizontal zoom, all **11 curve interpolation modes** (`Single Curve`, `Double Curve`, `Alt Single Curve`, `Alt Double Curve`, `Hold`, `Stairs`, `Smooth Stairs`, `Pulse`, `Wave`, `Half Sine`, `Smooth`), midpoint tension bending (`[-1, +1]` with double-click / **Reset tension**), `Ctrl+Drag` multi-point marquee selection and `Shift`/`Ctrl`/`Alt` drag modifiers, **Make Unique** (`makeAutomationClipUnique()`, cloning spline/LFO while clearing `targets`), and Audio Clip **Automate → Volume / Panning**.
- Added the floating **Automation Clip** Channel Settings window (`AutomationClipEditor` / `AutomationClipWindow`) with decoupled affine `MIN`/`MAX` range scaling, `TIME` multiplier (`0.25x–4.00x`), `ROOT NOTE` spinner, a 5-parameter tempo-synced **Built-In LFO** (`SPD`, `TENS`, `AK`, `NW`, `LVL`) with `Multiply`/`Add` combiner (`LfoCombinerMode`), 4-stage live telemetry (`RAW SPLINE`, `LFO SIGNAL`, `COMBINED`, `SCALED`), **Options** DSP tools & pills (`Copy state`, `Paste state`, `Flip vertically`, `Scale levels...`, `Normalize levels`, `Decimate points...` via Ramer-Douglas-Peucker, `Smooth up`, `Create sequence...`, `Analyze audio file...`), and **1-to-N Target Links** (up to `128` targets) with pre-compiled **Mapping Formula** bytecode (`AutomationFormulaBytecode`), 2D transfer curve preview, per-link de-zipper smoothing (`smoothingMs`), **Locate**, **Animate**, **Convert to Events**, and **Select in Playlist**.
- Added end-to-end creation, initialization, and persistence workflows: right-click **Create automation clip** / **Link to existing automation clip** on native controls and global **BPM**, **Tools → Last tweaked** for hosted VST3 instrument/effect parameters via `HostedProcessor::ParameterListener`, Browser **Current project → Generators / Effects** automatable parameter trees, **Initialized controls** (`Project::initializedControls`) under **Current project → Patterns → Initialized controls** with the **Settings → Workspace** auto-initialize toggle (`Don't initialize controls automatically` when disabled), backward-compatible **schema v11** serialization (`ProjectSerializer`, retaining `<= v10` when unused), and sample-accurate 24-bit WAV export parity (`WavExport`).

### Channel Sampler

- Added a floating **Channel Sampler** settings window (`ChannelSamplerEditor` / `ChannelSamplerWindow`) with vector FL-inspired mode icons (Waveform / Envelope / Wrench), custom beveled value-arc rotary knobs, recessed dropdown menus, a live center header parameter readout pill, and a persistent master strip (**ON** LED, **PAN**, **VOL**, **PITCH** + **RANGE** `1–48` semitones, and **TRACK** insert selector) synchronized bi-directionally with the Channel Rack and Channel Inspector. Open it by double-clicking any sampler or audio row in the Channel Rack, clicking **Sampler** in the Channel Inspector, or choosing **Open Sampler...** in the row menu (supports WAVs up to `48,000,000` samples).
- Implemented a non-blocking two-stage sampler DSP pipeline:
  - **Stage A (Cancellable Async Precomputed Cache)**: Rebuilds cached 32-bit float PCM buffers on a background `std::jthread` with cooperative `std::stop_token` cancellation (using fast synchronous paths for clear/short buffers while keeping slider drags 60 FPS and showing a `"Processing audio..."` overlay on heavy jobs) for **Wrench Tools** (`Remove DC offset`, `Reverse polarity`, `Normalize`, `Fade stereo`, `Reverse`, `Swap stereo`, `SMP START`, `LENGTH`, `IN`, `OUT`, `CROSSFADE`, `TRIM`), **Legacy Valve** effects (`BOOST`, `CLIP`, `EQ`, `RM MIX`/`RM FREQ`, `CUT`/`RES`, `REVERB`, `STEREO DELAY`, `POGO`), automatic sample-rate conversion (`Resample`), and optimized coarse-to-fine WSOLA / slice time-stretching (`Stretch`, `Stretch Pro` with `FORMANT` tilt, `e3 generic`, `e3 mono`, `Slice stretch`, `Slice map`).
  - **Stage B (Real-Time Polyphonic Voice Engine)**: Upgraded `Sequencer` sampler voices with 4-point cubic Hermite interpolation, per-frame **live pitch & `Resample` time-stretch modulation** on already-playing voices (`PITCH`, `RANGE`, `tsPitch`, `tsMul`, `tsTime`), automatable `START OFFSET`, live forward and ping-pong loop sustain (`Use loop points`, `Ping pong loop`), 6 cosine S-curve `DeclickMode` boundary envelopes, optional `-3 dB` circular panning law, and **INS** / **MISC** articulation.
- Added the **INS** tab (5 independent DAHDSR envelopes and tempo-synced LFOs targeting `Pan`, `Vol`, `Mod X`, `Mod Y`, and `Pitch`, plus a resonant multi-mode State-Variable Filter) and the **MISC** tab (`Cut` / `Cut By` choke groups, `Max Polyphony`, `Portamento` slide, and `Root Note` mapping).
- Added a high-speed 4096-bin peak-mipmap **Waveform Viewport** displaying the post-precomputed buffer, beat grid, `START OFFSET` and loop markers, step-length + tempo-sync icon badge, sample telemetry (`kHz`, bit depth, peak dBFS, `REV` flag), horizontal mouse-wheel zoom overview strip, click-to-audition through the assigned Mixer track, and a dedicated **Stop Audition** vector button.
- Added WAV `cue ` / `smpl` region/loop metadata parsing and backward-compatible project **schema v10** persistence (retaining `<= v9` when sampler settings are default) and full offline `WavExport` parity.
- Linked **Playlist Audio Clips** directly to their matching **Channel Sampler**: double-clicking any Playlist audio clip (or choosing **Open in Channel Sampler...**) opens its sampler, and any edits (`Reverse`, Precomputed Tools/Valve, live `PITCH`/`RANGE`, `Time stretching`, `START OFFSET`, `Loop`, `INS` Envelope/LFO/SVF Filter, `VOL`/`PAN`/Mute, and `TRACK` routing) reflect immediately in Playlist clip waveforms/durations, Song-mode playback, and WAV exports.

### Channel Rack & Mixer Improvements

- Unified the Channel Rack row menu (`ChannelRackComponent::showChannelMenu()` / `showAutomationActions()`) with **Replace** (`Basic Synth`, `Hexion`, `Sampler`, and scanned VST3 instruments), **Duplicate**, **Delete**, **Rename, color & icon...** (also bound to **F2** in the Channel Rack), and a **Steps** submenu (`Fill every 2/4/8 steps`, `Rotate left`, `Rotate right`), plus drag-to-Playlist (`musika-file:`) for audio sampler rows and deduplicated `Audio` filter visibility (`isAssetVisibleInAudioRows()`).
- Added `ChannelCustomizeDialog` with 80-character name synchronization across the Project, Patterns, Channel picker, Piano Roll caption, and open Channel Sampler/Hexion/Automation Clip windows, an `Auto` reset + **18 preset color swatches**, and **20 vector icons** (`Auto` + 19 instrument/clip icons in `ChannelIcons.h`).
- Aligned default audio sampler Piano Roll pitching to **C5** (`SamplerMiscSettings::rootNote = 72`), while preserving **C4** (`60`) when opening `< v12` projects (`ProjectSerializer::readSampler()`).
- Added automatic Mixer track naming synchronized from routed and renamed channels (`Project::syncAutoBusName()`), plus right-click **Rename track...** and **Reset name** on Mixer strips propagated to Channel Rack routing dropdowns, the Channel inspector, the Channel Sampler title bar, and Mixer route/send dialogs.
- Added zero-ghost automation deletion cleanup in `Sequencer::syncAutomationSnapshotAtomics()` so deleting an automation channel clears active target/telemetry atomics, de-zippers, and voices immediately without stale modulation values.
- Added backward-compatible project **schema v12** persistence (`ProjectSerializer`, retaining `<= v11` when channel colors/icons and Mixer track names are unused).

### Audio Interface, External Input & Disk Recording

- Added multi-channel audio input support in `AudioEngine` and **Settings → Audio** (up to 64 physical input channels with automatic `(0, 2)` output-only fallback, `PlaybackTrackingMode` (`Driver`, `Hybrid`, `Mixer`), live Round-Trip Latency (RTL) telemetry, `workspace.xml` device/tracking persistence, and opt-in Windows Steinberg ASIO support via `MUSIKA_ENABLE_ASIO` / `MUSIKA_ASIO_SDK_DIR`).
- Added per-bus `MixerInputBinding` in the Mixer Strip and Track Inspector: **Stereo Pairs** (`In 1 - In 2`) and **Mono** dual-duplication (`In 1`) routing, 5 recording pickup taps (`EXT`, `MIX`, `FX`, `EQ`, `LVL`), 3-state Software Monitoring Gate (`Off`, `When Armed`, `On`), **Always meter external input** pre-fader strip metering, and per-track **Manual IDC** (`±48000` samples).
- Added lock-free SPSC (`juce::AbstractFifo`) 32-bit IEEE float WAV disk recording (`AudioRecorder`) with automatic RTL + positive/negative IDC sample alignment, a dedicated **Record audio** transport button synchronized with precount and Song-mode playback, automatic Playlist `AudioAsset` + non-overlapping `Clip` placement on stop, and atomic `ProjectHistory` undo/redo.
- Added backward-compatible project schema v9 serialization for `MixerInputBinding` (retaining `<= v8` when all bindings are default).

### Metronome & Tempo Tapper

- Added sample-accurate `MetronomeBank` with 5 resident 32-bit float click presets (`Hi-hat`, `Tick`, `Beep`, `Cowbell`, `Pulse`), `+500c` 4-point cubic Hermite Beat 1 pitch accenting, `4/4`, `3/4`, `5/4`, and `6/8` time signature support, `-12` to `+12 dB` gain with `> 0 dB` `tanh()` soft-clipper, preview mixer bus routing, solo-aware auditioning, and `WavExport` offline suppression.
- Added `1–2` bar **Recording precount** (`Ctrl+P`) with negative-bar transport countdown and **Precount only when recording** option.
- Added floating **Tempo Tapper** (`Ctrl+F5` or right-click **BPM**) with `std::chrono::steady_clock` rolling $\Delta t$ averaging, `2500 ms` inactivity reset, `Apply`/`Preview`, `Mute`, `Sync` Beat 1 phase alignment, `Round`, momentary `±2%` `− Nudge` / `Nudge +`, and live jitter/interval telemetry chart.

### Stability & Shutdown

- Hardened application shutdown to prevent lingering or suspended processes on exit: `AudioEngine::shutdown()` now stops the sequencer, recording session, MIDI input, and audio device before UI teardown; `AudioRecorder` and `StreamSource` worker threads use bounded `stopThread` timeouts; and closing the window dismisses open file choosers and clears streamed assets cleanly.

### Licensing, Packaging & Compliance

- Added [NOTICE.md](NOTICE.md) documenting GNU AGPL-3.0-or-later (`LICENSE`), Corresponding Source availability, bundled third-party licenses (JUCE, Steinberg VST3 SDK with trademark notice, FLAC, Ogg Vorbis, jpeglib, libpng, zlib, HarfBuzz, SheenBidi, Catch2 test-only notice), and the exclusion of Steinberg's proprietary ASIO SDK from official releases.
- Updated `cmake/WindowsInstaller.cmake` and `packaging/Musika.nsi` to install `LICENSE.txt` and `NOTICE.md` alongside `Licenses/`, populate `LegalCopyright` and `URLInfoAbout`, and uninstall all license files cleanly.
- Added `SPDX-License-Identifier: AGPL-3.0-or-later` and `Copyright (C) 2026 MusikaAudio` headers across all Musika source files in `src/`, and added **File → About Musika...** in the UI for interactive license, warranty, source, and third-party notice access.
- Updated `.github/workflows/release-windows.yml` to automatically generate release notes from `CHANGELOG.md` and fall back to unsigned GitHub Release publishing when SignPath credentials are not configured.

## 0.5.0

### Hexion synthesizer

- Added Hexion to the Channel Rack instrument menu with a native editor, a persistent 9×9 FM/RM routing matrix, and five factory patches.
- Added six operators with waveform morphing, 256-partial additive synthesis, and plucked-string synthesis. Hexion includes three chainable filters, editable articulation and waveshaping curves, up to nine unison voices, stereo effects, and master EQ.
- Hexion supports live MIDI, the typing piano, and Piano Roll sequencing. Projects save each channel's patch in schema v8. WAV export uses the patch's separate Render quality settings and ends at the final Playlist clip.

### Browser

- Replaced the flat sample list with an owner-drawn FL Studio-inspired 6-zone Browser combining a multi-folder Virtual File System (Samples, Presets, Projects) with live DAW project introspection under **Current project** (History, Patterns, Effects, Generators, Remote control, Samples) and an MRU **Recent files** section.
- Added six saved view tabs (**ALL**, **PROJECT**, **PLUGINS**, **PRESETS**, **SOUNDS**, **STARRED**) with independent expansion states, thumbnail toggles, and scroll offsets persisted in `browser_state.json`.
- Moved tree scrolling to a 15 px **left-edge micro-scrollbar rail** so rightward drag-and-drop gestures from samples, instruments, effects, and patterns into the Channel Rack, Playlist, and Mixer never collide with a right-hand scrollbar.
- Added variable-height virtualized rows (`23 px` standard text rows with 1 px vertical trunk & L-connector guide lines, and `88 px` visual plugin/preset thumbnail rows) backed by prefix-sum Y-offset layout and `O(log N)` binary-search viewport culling.
- Added FL Studio-compatible `.nfo` + `.png` sidecar thumbnail parsing alongside DPI-independent procedural GUI thumbnails for Basic Synth, built-in Mixer effects, and scanned VST3 plugins, decoded asynchronously in a bounded LRU cache.
- Added a reactive bottom metadata inspector (`Title`, `Date`, `Size`, `Path` over category vector watermarks) that switches to an interactive audio waveform scrubber with sample stats and **Stop** control when an audio file is selected.
- Added a collapsible **TAGS** filter pill drawer, instant incremental search with automatic ancestor expansion, starring/favorites, and a draggable Library sidebar splitter persisted in `workspace.xml`.
- Extended drag-and-drop across editors so instruments drop into the Channel Rack, patterns from **Current project** drop onto Playlist lanes, and built-in/VST3 effects drop onto Mixer tracks.

### Interface

- The Windows app icon follows the active workspace theme.

## 0.4.0

### MIDI and recording

- Added USB MIDI input and live monitoring through the Mixer. Select devices in **Settings → MIDI** (**F10**) and play a sampler, Basic Synth, or VST3 instrument with the transport stopped or running. The MIDI settings show connection status, received note counts, and Windows USB device errors, and can rescan for inputs.
- Added **Typing piano** (**Ctrl+T**) with octave and velocity settings, scale and chord layouts, drum pads, and optional snapping of incoming notes to the Piano Roll scale.
- Added **Step entry** (**Ctrl+E**) for notes, chords, rests, and ties. Added live **Record notes** in Pattern mode with optional onset quantization and loop overdub.
- Added **MIDI mappings** (**Ctrl+J**) for device and channel routing, project and focus-aware global CC learn, ordered batch learn, and pickup.

### Channel Rack and audio

- Added All, Instruments, and Audio filters to the Channel Rack. Add streamed audio sources before arranging them, drag them into the Playlist as reusable clips, and relink missing source files from the Rack.
- Added step painting and erasing, fill and rotation commands, and an inline step velocity and pan editor. The Rack and Piano Roll share the same note values.
- Added channel gain and mixer routing to instrument rows in the Rack. The controls stay in sync with the Channel panel.
- Fixed an intermittent shutdown hang after opening streamed audio.

### Mixer

- Added a selected-track Mixer inspector with ten effect slots, wet/dry and bypass controls, and a switch to bypass the whole effects rack.
- Added Mixer controls for routing exclusively to a bus and feeding an external detector signal to Musika's Compressor. Solo follows the audible routes and sidechains you need for monitoring. WAV exports use the saved mix.
- Added track EQ, polarity inversion, left/right swap, stereo width, and optional circular panning, plus dB faders and stereo meters with peak hold.

### Interface and project files

- Grouped Workspace, Audio, and MIDI in one Settings window. Added icons with hover labels to the transport, MIDI controls, and Mixer inspector tabs.
- Musika writes the newest project format required by the features you use. Reusable Rack audio requires schema v5, new Mixer settings such as sidechains require v6, and project-saved MIDI assignments require v7. Older projects retain their sound on open.

## 0.3.2

- Channel Rack steps create editable C5 notes in the Piano Roll. Rows switch from step buttons to a single clickable note preview when the sequence needs the Piano Roll. Click the preview to open that channel at the chosen time.
- Added an enable checkbox and a compact pan knob to every Channel Rack row. Both controls update the shared channel settings during playback and support undo, redo, and project save.
- Existing projects with legacy step triggers retain their original playback.

## 0.3.1

- Added dockable Channel Rack, Piano Roll, Playlist, and Mixer panes. Drag a pane to float it inside Musika or snap it into a split. Resize panes, close and reopen them, and restore the default layout from the Workspace menu. Musika remembers the layout between sessions.
- Added collapsible side panels, theme presets, a custom accent colour, and rebindable shortcuts. Editor buttons and shortcuts open or focus panes while preserving the current playback mode and position.
- Added Piano Roll multi-selection, group move, duplicate and delete, note splitting, group velocity editing, per-note panning for sampler and Basic Synth channels, and grid panning with a fixed keyboard and bar ruler.
- Added editor maximise and restore, a transport output volume knob, and draggable playheads in the Playlist, Piano Roll, and Channel Rack.
- Added Piano Roll cut, copy, and paste between channels and patterns, tool icons with hover labels, and splitting across selected notes at a shared point.
- Added chord presets with complete voicings and spelled chord tones, including sevenths, extended chords, and altered dominants.
- Added **Move sequence** to the Channel Rack and Piano Roll. It transfers notes and steps in the active pattern to another instrument and merges them with that instrument's existing sequence.
- Added clickable Channel Rack note previews that show pitch, timing, and duration above the step buttons. Clicking a preview opens the Piano Roll for that instrument at the corresponding time.
- Added a three-band equalizer and live insert panels for EQ, low-pass filtering, compression, reverb, and delay, with draggable graphs and gain reduction metering. Detailed effect settings use project schema v4. Older projects retain their original effect processing on open.
- Added an on-demand Windows smoke-test workflow and expanded automated coverage for effects, note editing, sequence moves, and workspace interactions.

## 0.3.0

- Added the Musika logo to the application and Windows `.musika` project files. Double-click a project in Explorer to open it.
- Added VST3 instruments and mixer effects, plugin scanning in a separate process, native plugin editors, and project recall for plugin settings.
- Added Basic Synth, low-pass filter, compressor, delay, and reverb. The first Piano Roll note in an empty project creates a Basic Synth channel.
- Fixed sample previews continuing after pressing the main Stop button. Added a Stop preview button to the Library.
- Redesigned the workspace around the Playlist, with a docked Mixer, a Library sidebar, dedicated channel controls, and color-coded clips.
- Added multi-bar patterns, Piano Roll zoom and velocity editing, and a scrollable Playlist with overlapping pattern instances and disk-streamed audio clips.
- Added audio trim, split, slip, fades, and relinking. Added independent mixer destinations, expandable inserts, post-fader sends, and peak dBFS meters.
- Added project undo and redo, backward-compatible project schema v2, and cancellable 24-bit stereo WAV export through Master.

## 0.2.0

- Reworked the workspace with a persistent sample browser and dedicated Channel Rack, Piano Roll, Playlist, and Mixer editors.
- Connected imported samples, step triggers, pitched notes, and Playlist instances to the audio callback. Added Pattern and Song playback modes.
- Added channel routing and gain, pan, mute, and meters for Master and four insert buses.
- Added New, Open, Save, and Save As, with unsaved-change prompts and missing-sample relinking. Introduced project schema version 1 with a legacy 0.1.0 reader.
- Added the user guide and automated coverage for playback and project persistence.

## 0.1.0

- Introduced the JUCE desktop shell, directory browser and preview, transport prototype, sequence editors, plugin discovery code, and initial JSON serializer.
