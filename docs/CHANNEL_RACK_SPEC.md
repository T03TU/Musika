# Channel Rack Specification

Musika's Channel Rack (`src/ui/ChannelRackComponent.h/.cpp`, `src/engine/Project.h`) manages generator, audio sampler, audio clip, and automation channels alongside per-pattern step sequencing and Mixer routing.

## Architecture & 4 Filter Views

- **Filter Tabs**: `All`, `Instruments` (synths/VST3 generators), `Audio` (samplers plus deduplicated streamed Playlist audio sources via `isAssetVisibleInAudioRows`), and `Automation` (`ProcessorKind::automation` channels).
- **Step Grid & Piano Roll Preview**: Supports arbitrary pattern bar lengths up to `maxPatternBars = 4096` via a dynamic `StepGrid` (`src/engine/Pattern.h`) and editable Top Ribbon `bars` selector, toggling between the 16th-note step grid (with inline `Velocity` and `Pan` step parameter bars) and miniature Piano Roll note previews, with clip-bounds horizontal and vertical viewport culling in `ChannelRackComponent::paint()`. Automation rows render an inline mini-spline preview (with Piano Roll note bars when note-gate notes exist).
- **Live Modulation Telemetry**: `ChannelRackComponent::paintOverChildren` renders 30 Hz live automation arcs (`AutomationUiHelper`) over modulated channel `Gain`, `Pan`, and `Mute` controls.
- **Active Lane Indicators**: Each instrument/sampler and automation row renders a vertical light bar on its left edge (before the mute checkmark) driven by `Sequencer::channelMeter()`. The bar blinks in sync with pattern triggers, audio playback, and active automation strictly during Play (`~140 ms` decay) via dirty-rect `refreshActivityMeters()` updates; muted rows and stopped playback remain unlit.

## Unified Channel Row Actions & Drag-to-Playlist

- **Standard / Instrument Rows (`...` button or right-click)**: **Open Piano Roll...**, **Open Sampler...** / **Open Instrument...**, **Rename, color & icon...** (or `F2` shortcut), **Automate Mute...**, **Replace** submenu (`Sampler`, `Basic Synth`, `Hexion`, scanned VST3s), **Duplicate**, **Delete**, **Copy pattern** (`Ctrl+C`), **Paste pattern** (`Ctrl+V`, auto-extending target pattern bars when within Playlist bounds or clipping to fit while keeping the destination name), and **Steps** (`Fill every 2/4/8 steps`, `Rotate left`, `Rotate right`). Clicking a row's step grid selects that row automatically.
- **Checkmark Mute / Solo Toggle**: Left-click the row's checkmark to toggle its mute state. **Right-click** the checkmark to solo that channel (muting every other channel across all filters), and **right-click** the same checkmark again to unmute every other channel unconditionally (recorded as one undo step). Use **`Shift+Right-Click`** on the checkmark (or **Automate Mute...** in the row menu) to open mute automation.
- **Automation Rows (`...` button or right-click)**: **Open Channel Settings...**, **Rename, color & icon...**, **Open Piano Roll (Note Gate)...**, **Place in Playlist**, **Duplicate**, and **Delete Automation Channel**.
- **Drag-to-Playlist**: Dragging channel rows places clips directly onto Playlist lanes using `musika-file:` (audio sampler), `musika-audio-source:` (streamed audio asset), or `musika-automation:` (automation channel).

## Channel Customization (`ChannelCustomizeDialog`)

- **Rename (`src/ui/ChannelCustomizeDialog.h/.cpp`)**: Up to `80` characters, synchronized across all patterns and auto-named Mixer tracks (`Project::renameChannel`).
- **Colors & Vector Icons (`src/ui/ChannelIcons.h`)**: Assign a reset/`Auto` color or pick from **18 preset swatches** (`channelColourSwatches`), plus **20 vector icons** (`ChannelIcon`: `Auto` + 19 custom icons resolved via `resolveChannelIcon`).

## C5 Default Audio Sampler Pitching

- `SamplerMiscSettings::rootNote` defaults to `72` (`C5` in `ChannelSamplerEditor`), matching `rackStepPitch = 72` (`src/engine/Pattern.h`) so both Rack steps and `C5` Piano Roll notes play samplers at unity pitch (`1.0x`).
- Projects saved below schema `v12` preserve `rootNote = 60` (`C4`) on load (`legacyStepPitch = 60`).

## Mixer Track Auto-Naming & Custom Renaming

- **Auto-Naming (`Project::syncAutoBusName`, `Project::busDisplayName`)**: Routing (`setChannelDestination`) or renaming a non-automation channel automatically updates its destination Insert bus (`1–125`, `maxBusCount = 126`) unless `Bus::customName` is set.
- **Custom Renaming (`MixerComponent::showStripNameMenu`)**: Right-clicking a Mixer strip label opens **Rename track...** (up to `80` characters, setting `Bus::customName = true`) or **Reset name** (clearing `customName` to restore automatic naming; entering a blank name also resets).
- **UI Propagation**: Resolved bus names (`busDisplayName`) appear in Channel Rack routing pickers, Mixer routing menus, and send dialogs.

## Zero-Ghost Automation Deletion & Schema v12

- **Zero-Ghost Deletion (`Sequencer::syncAutomationSnapshotAtomics`)**: Removing a channel (`Project::removeChannel`), clip, or target immediately prunes linked targets and orphaned `InitializedControl` entries, clearing active target slots, UI telemetry, de-zipper states, active automation voices, and `targetDriven` flags.
- **Persistence (`src/storage/ProjectSerializer.cpp`)**: JSON **schema v12** serializes channel `colour`, `icon`, and bus `name` / `customName`. Projects not using v12 features continue writing `<= v11`.
