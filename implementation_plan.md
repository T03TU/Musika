# Musika — Implementation Plan

## Goal Description
Build **Musika**, a Windows-first Digital Audio Workstation (DAW) inspired by FL Studio, using **C++20** and the **JUCE** framework. The DAW will feature FL Studio's signature pattern-based workflow—Channel Rack (Step Sequencer), Piano Roll, Playlist (Arrangement), and Mixer—alongside **VST3 instrument and effect hosting** and a **Directory Management System** for organizing sample libraries, project files, and plugin paths.

---

## Architecture Overview

```mermaid
flowchart TD
    UI["Musika UI (JUCE LookAndFeel)"] --> Transport["Transport & Clock"]
    UI --> Browser["Directory Manager & Browser"]
    UI --> ChannelRack["Channel Rack / Step Sequencer"]
    UI --> PianoRoll["Piano Roll"]
    UI --> Playlist["Playlist / Arrangement"]
    UI --> Mixer["Mixer (Inserts & Master)"]

    Transport --> Engine["Audio Engine (AudioProcessorGraph)"]
    ChannelRack --> Engine
    PianoRoll --> Engine
    Playlist --> Engine
    Mixer --> Engine

    Engine --> VSTHost["VST3 Plugin Host (KnownPluginList)"]
    Engine --> AudioIO["Windows Audio I/O (ASIO / WASAPI)"]
    Browser --> FileIndex["Directory & Sample Indexer"]
```

---

## Proposed Project Structure

### Build & Dependencies
#### [NEW] `CMakeLists.txt`
- C++20 standard, CMake 3.22+.
- FetchContent or submodule for **JUCE** (with `JUCE_PLUGINHOST_VST3=1`, `JUCE_ASIO=1` optional/SDK-gated, `JUCE_WASAPI=1`).
- **Catch2** (or `juce::UnitTest`) for automated unit testing.

---

### Core Modules (`src/`)

#### 1. Audio Engine (`src/engine/`)
- **[NEW] `AudioEngine.h` / `AudioEngine.cpp`**: Wraps `juce::AudioDeviceManager` and `juce::AudioProcessorGraph`. Manages sample rate, buffer size, ASIO/WASAPI device selection, and real-time audio callback.
- **[NEW] `TransportController.h` / `TransportController.cpp`**: Sample-accurate playhead, BPM/tempo, time signature, Pattern vs. Song mode, loop regions, and metronome.
- **[NEW] `Pattern.h` / `Pattern.cpp`**: Holds per-channel step sequencer data (16/32/64 steps) and Piano Roll MIDI note events.

#### 2. VST3 Plugin & Effect Hosting (`src/plugins/`)
- **[NEW] `PluginManager.h` / `PluginManager.cpp`**:
  - Uses `juce::AudioPluginFormatManager` with `juce::VST3PluginFormat`.
  - Maintains `juce::KnownPluginList` serialized to XML/JSON in `%APPDATA%/Musika/plugins.xml`.
  - Supports **safe background scanning** (and crash-resilient out-of-process scanning) of user-configured VST3 directories (defaulting to `C:\Program Files\Common Files\VST3`).
  - Separates **Instruments (Synths)** for the Channel Rack and **Effects** for Mixer Insert slots.
- **[NEW] `PluginWindow.h` / `PluginWindow.cpp`**: Hosts native VST3 editor GUIs (`createEditorIfNeeded()`) in floating/dockable windows.

#### 3. Directory Management System (`src/storage/`)
- **[NEW] `DirectoryManager.h` / `DirectoryManager.cpp`**:
  - Manages user-defined root folders for **Samples**, **Projects**, **VST3 Plugins**, and **Presets**.
  - Indexes audio files (`.wav`, `.flac`, `.ogg`, `.mp3`, `.aiff`) with metadata (duration, sample rate, BPM/key tags if present).
  - Supports favorites, custom collections/tags, and instant search filtering.
  - Persists directory configuration in `%APPDATA%/Musika/config.json`.
- **[NEW] `ProjectSerializer.h` / `ProjectSerializer.cpp`**: Saves and loads `.musika` project files (JSON manifest + embedded/referenced sample paths + VST3 state chunks).

#### 4. FL Studio-Style UI (`src/ui/`)
- **[NEW] `MainWindow.h` / `MainWindow.cpp`**: Top-level window with custom dark-theme `MusikaLookAndFeel`, top transport bar, and dockable/tabbed workspace.
- **[NEW] `BrowserPanel.h` / `BrowserPanel.cpp`**: Left-side Directory Manager tree view with drag-and-drop onto Channel Rack / Playlist and click-to-preview audio.
- **[NEW] `ChannelRackComponent.h` / `ChannelRackComponent.cpp`**: FL-style step sequencer grid + instrument/sampler channel strips (mute/solo, volume, pan, mixer track routing).
- **[NEW] `PianoRollComponent.h` / `PianoRollComponent.cpp`**: Zoomable MIDI note grid, velocity lane, snap-to-grid (1/4, 1/8, 1/16, 1/32, None), and draw/erase/select tools.
- **[NEW] `PlaylistComponent.h` / `PlaylistComponent.cpp`**: Multi-track timeline for arranging Pattern clips and Audio clips.
- **[NEW] `MixerComponent.h` / `MixerComponent.cpp`**: Master bus + N insert tracks with level meters, faders, panning, and 8-10 VST3 effect insert slots per track.

---

## Phased Implementation Roadmap

1. **Phase 1 — Foundation & Audio Engine**: CMake + JUCE setup, `AudioEngine` (WASAPI/ASIO), `TransportController`, and basic `MainWindow` with transport bar.
2. **Phase 2 — Directory Management & Browser**: `DirectoryManager` indexing, `BrowserPanel` tree view, audio preview on click, and config persistence.
3. **Phase 3 — VST3 Plugin & Effect Hosting**: `PluginManager` scanning, `KnownPluginList` caching, loading VST3 instruments/effects, and `PluginWindow` GUI hosting.
4. **Phase 4 — Channel Rack & Piano Roll**: Step sequencer grid, internal sampler channel, MIDI routing to VST3 instruments, and `PianoRollComponent`.
5. **Phase 5 — Mixer & Effects Routing**: Multi-track `MixerComponent` wired into `AudioProcessorGraph` with VST3 effect insert chains.
6. **Phase 6 — Playlist & Project Save/Load**: Pattern/Audio clip arrangement in `PlaylistComponent` and `.musika` project serialization.

---

## Verification Plan

### Automated Tests
- Build and run unit tests via CMake/CTest:
  ```powershell
  cmake -B build -G "Visual Studio 17 2022" -A x64
  cmake --build build --config Debug
  ctest --test-dir build -C Debug --output-on-failure
  ```
- Unit tests will cover:
  - `TransportController` sample-accurate beat/bar/tick math.
  - `DirectoryManager` folder scanning, indexing, and search filtering.
  - `ProjectSerializer` round-trip save/load integrity.

### Manual Verification
1. Launch `Musika.exe` on Windows and select WASAPI or ASIO output in Audio Settings.
2. Add a sample folder in the Directory Manager, search for a `.wav` sample, and click to preview it.
3. Scan `C:\Program Files\Common Files\VST3`, load a VST3 synth into the Channel Rack, and open its plugin GUI.
4. Program a 16-step beat in the Channel Rack and edit a melody in the Piano Roll; verify playback in Pattern mode.
5. Route the channel to Mixer Track 1, insert a VST3 effect (e.g., reverb/EQ), and verify wet/dry processing.
6. Save the `.musika` project, restart Musika, and reload the project to confirm state restoration.

## Future milestone — Advanced MIDI hardware integration

1. Add explicit source and destination ports to the MIDI routing model. Enumerate MIDI outputs, support reconnect by device identifier, and deliver timestamped note and controller output from the transport. Define clock, Start, Continue, and Stop behavior for an opt-in sync destination. Test device loss and loopback feedback prevention before offering virtual port routing.
2. Add controller feedback and scripting after the port API is stable. Give scripts a documented event and command API and a dedicated execution context. Send feedback through the MIDI output service. Verify script failures leave the audio thread and other devices usable.
3. Build Playlist performance triggers on top of MIDI routing. Define clip and scene trigger bindings, quantized launch boundaries, and the interaction with ordinary Song playback. Verify launch, stop, and focus behavior with overlapping clips and a physical pad controller.
