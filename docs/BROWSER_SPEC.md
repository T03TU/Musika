# Musika Browser Specification

Musika's Library Browser is an owner-drawn, non-native 2D retained-mode widget modeled on FL Studio 21+'s Browser architecture. It unifies physical OS folders with live DAW project introspection in a virtualized, variable-height tree.

## 6-Zone Layout

| Zone | Component | Behavior |
| --- | --- | --- |
| **Zone 1** | Top Filter Tab Bar (`28 px`) | Six saved view presets: `ALL`, `PROJECT`, `PLUGINS`, `PRESETS`, `SOUNDS`, `STARRED`. Each tab independently persists expanded folder IDs, scroll offset, locked tags, and visual thumbnail visibility. Right-click a tab to toggle thumbnails or reset its view. |
| **Zone 2** | Left-Edge Micro-Scrollbar (`15 px`) | Positioned on the left edge with up/down chevrons and a proportional draggable thumb. No right-hand scrollbar is shown so rightward drag-and-drop gestures into the Channel Rack, Playlist, or Mixer are never intercepted. |
| **Zone 3** | Hierarchical Tree & L-Guides | Standard rows (`23 px`, root headers `26 px`) with 1 px vertical trunk rails and horizontal L-shaped branch ticks. **Current project** renders inside a recessed dark group box with coral category accents; **Recent files** uses a mint accent. |
| **Zone 4** | Variable-Height Visual Thumbnails | Plugin and preset entries expand to `88 px` rows showing either a paired `.png` sidecar snapshot or a DPI-independent procedural GUI card (`Basic Synth`, `Hexion`, `Equalizer`, `Low-pass filter`, `Compressor`, `Reverb`, `Delay`, and scanned VST3s). Uses prefix-sum Y-offsets and `O(log N)` binary-search viewport culling. |
| **Zone 5** | Reactive Metadata & Waveform Inspector | Displays `Title`, `Date`, `Size`, and wrapped `Path` over a subtle bottom-right category vector watermark. Selecting an audio sample switches the pane to an interactive waveform peak scrubber with sample rate, bit depth, duration, and **Stop** preview control. |
| **Zone 6** | Tag Drawer & Incremental Search Footer | Collapsible `TAGS` pill drawer, instant case-insensitive substring search with automatic ancestor expansion and dead-branch pruning, clear (`x`) button, and `+` folder/rescan menu. |

## Hybrid Data Model

- **Live DAW State (`Current project`)**: Synchronized automatically on project edits, undo/redo, and plugin scans:
  - **History**: Live `ProjectHistory` revision stack (`Last reset`, undo states, current revision, redo states); double-click or context-menu to restore a revision.
  - **Patterns**: Active patterns in the project (click/double-click to select, drag onto a Playlist lane, or right-click **Delete pattern** with Playlist clip cleanup confirmation when clips reference the pattern), plus **Initialized controls** (`NodeKind::initializedControl`; right-click to delete individual controls or clear all).
  - **Effects**: Loaded Mixer Master/Insert effect slots (double-click to open controls) with expandable automatable parameter trees (`NodeKind::automatableParam`; right-click **Create automation clip** / **Link to existing automation clip**).
  - **Generators**: Channel Rack samplers, instruments (with expandable `NodeKind::automatableParam` parameter trees), and automation clips (`PayloadKind::automationClip`; double-click or context menu **Open Automation Clip Editor...**, or drag onto a Playlist lane).
  - **Remote control**: Project automation links (double-click opens Automation Clip Editor) alongside project and global MIDI CC routes.
  - **Samples**: In-use sampler and streamed Playlist audio files.
  - **Backups**: Timestamped autosave and overwrite snapshots for the active project from the resolved backup folder (double-click or context menu **Open project** to recover).
- **MRU Cache (`Recent files`)**: Tracks up to 24 recently used samples, plugins, and `.musika` projects.
- **Plugin Database**: Built-in `Basic Synth` and `Hexion`, built-in Mixer effects (`Equalizer`, `Low-pass filter`, `Compressor`, `Reverb`, `Delay`), and scanned VST3 instruments/effects.
- **Physical VFS Folders**: Managed via `DirectoryManager` across `Samples`, `Presets`, and `Projects` categories (up to `30` custom search folders, configurable in the Browser or **Settings → File**, with custom `Browser name` aliases falling back to the directory leaf name). Audio sample context menus also expose **Open in audio editor** and **Open with** when external tools are configured in **Settings → File**.

## Sidecar `.nfo` & `.png` Pairing

Preset files (`.fst`, `.musikapreset`) and folders support FL Studio-compatible `.nfo` sidecar files in the same directory:

```ini
Tip=Classic 3-oscillator synth
Bitmap=3x Osc.png
Tags=Synth, Generator, Classic
ColIndex=4
```

`NfoSidecar` resolves `Bitmap=` relative to the `.nfo` directory (checking `<dir>/<Bitmap>` and `<dir>/Artwork/<Bitmap>`), and falls back to `<stem>.png` if no `.nfo` file is present. Images and audio waveform peaks are decoded asynchronously on a background worker thread into bounded LRU caches (`BrowserThumbnails`).

## Drag-and-Drop Payloads

| Payload Prefix | Source Nodes | Drop Targets |
| --- | --- | --- |
| `musika-file:` | Audio samples (`.wav`, `.flac`, `.ogg`, `.aiff`, `.aif`) | Channel Rack (sampler / audio source), Playlist (streamed audio clip) |
| `musika-instrument:` | Built-in `Basic Synth` & `Hexion`, scanned VST3 instruments | Channel Rack |
| `musika-effect:` | Built-in Mixer effects, scanned VST3 effects | Mixer strips & Mixer inspector |
| `musika-pattern:` | `Current project → Patterns` | Playlist lanes |
| `musika-automation:` | `Current project → Generators` (automation clips) | Playlist lanes (places automation clip); double-click / context menu opens editor |
| `musika-preset:` | `.fst` / `.musikapreset` files | Channel Rack |
| `musika-project:` | `.musika` project files | Double-click / context menu to open project |

## Persistence

- **Managed directories**: `%APPDATA%\Musika\config.json`
- **Browser view state, stars, and MRU recents**: `%APPDATA%\Musika\browser_state.json` (cleared via **Settings → File → Troubleshooting... → Reset browser cache**)
- **Library sidebar width & collapse state**: `%APPDATA%\Musika\workspace.xml` (`library`, `libraryWidth`)
