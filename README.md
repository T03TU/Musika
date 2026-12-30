# Musika 0.9.0

Musika is a Windows-first digital audio workstation for sample-based music. It uses C++20 and JUCE for the desktop interface, audio devices, and media decoding.

[Download Musika 0.9.0 for Windows x64](https://github.com/T03TU/Musika/releases/download/v0.9.0/Musika-0.9.0-Windows-x64-Setup.exe)

Run **Musika Studio Setup** on Windows 10 or 11 x64 to install, update from GitHub, repair, or uninstall Musika, then open **Musika** from the Start menu. See [GitHub Releases](https://github.com/T03TU/Musika/releases) for release notes, standalone `payload.zip` / `manifest.json` assets, and SHA-256 checksums.

> **Note:** Official Windows installers (including `0.9.0`) are currently **unsigned**—automated code signing via SignPath Foundation is a future milestone pending community adoption. Verify the release SHA-256 checksum on [GitHub Releases](https://github.com/T03TU/Musika/releases) before running Setup.

| Component | Implementation |
| --- | --- |
| Workspace, Ribbon & Themes | Theme-synced native `560 × 360 px` startup loading screen (`StartupSplashWindow`), custom `32 px` theme-matched title bar, 10-section draggable two-row modular ribbon (**Project**, **Pattern**, **Transport**, **Metronome**, **Tempo**, **Input**, **Monitor**, **Settings**, **Editors**, **Workspace**) with 4 display modes (`AlwaysVisible`, `AutoHide`, `Floating`, `Hidden`) and 3 icon density presets (`Compact`, `Default`, `Comfortable`), lock-free `30 Hz` Global Audio Monitor (`Combined`, `Oscilloscope`, `StereoMeter`), and 9 studio theme presets with live colour/contrast/corner overrides persisted in `workspace.xml`. |
| Browser | Owner-drawn 6-tab Browser (`ALL`, `PROJECT`, `PLUGINS`, `PRESETS`, `SOUNDS`, `STARRED`) unifying sample/preset/project folders with live `Current project` state (including `Generators`/`Effects` automatable parameter trees and `Initialized controls`) and `Recent files`, left-edge micro-scrollbar, visual plugin & `.nfo`/`.png` thumbnails, tag/substring search, reactive metadata & waveform scrubber, and drag and drop (`musika-file:`, `musika-instrument:`, `musika-effect:`, `musika-pattern:`, `musika-automation:`) into the Rack, Playlist, and Mixer. |
| Channel Rack and Piano Roll | Share sampler, Basic Synth, Hexion (block-optimized FM/RM/additive/plucked-string synth), OCTAFORM (148-preset GM1 physical-modeling workstation, 47-key drums, 808 Sub Lab, and SMF `.mid` import), KINETIK (32-pad drum kit plugin with 3 built-in kits and custom one-shot folder import), VST3 instrument, and Automation Clip (`Automation` filter) channels across reusable, deletable patterns of arbitrary length (up to 4096 bars). Manage rows with `Copy/Paste pattern` (`Ctrl+C`/`Ctrl+V`), `Replace`, `Duplicate`, `Delete`, custom names, 18 colour swatches, 20 vector icons, right-click checkmark solo toggle (`Shift+Right-Click` or `Automate Mute...` for mute automation), and left-edge active indicator light bars during Play; samplers default to C5 Piano Roll pitching. The Piano Roll features a toolbar channel switcher ComboBox, grouped `Note`/`View`/`Insert`/`Score` menus, 16 Color Groups with polyphonic Slide & Portamento, Ghost Channels, Scale Lock, 6 per-note control lanes, `Ctrl+D` deselect / `Ctrl+B` duplicate, keyboard nudging, and live-preview algorithmic score transformers. |
| Channel Sampler | Two-stage async DSP pipeline (`std::jthread` cached Precomputed Tools/Valve + lock-free real-time polyphonic voice engine), 7 time-stretch modes (`Resample`, `Stretch`, `Stretch Pro` + `FORMANT`, `e3 generic`, `e3 mono`, `Slice stretch`, `Slice map`), 4096-bin waveform viewport (up to 48M samples), INS DAHDSR/LFO/SVF articulation, MISC choke/polyphony/root mapping, and live-linked Playlist audio clips. |
| Automation Clips | Pattern-independent automation channels with inline Playlist spline editing (11 curve modes, `Clip focus`, `STEP`/`SLIDE`, marquee selection, `Make Unique`), floating Channel Settings (tempo-synced LFO, DSP tools, 1-to-N RPN Mapping Formulas), Piano Roll note-gate triggering, VST3 `Last tweaked` capture, and `Initialized controls`. |
| MIDI and typing piano | Play instruments from USB MIDI or a QWERTY keyboard, enter notes and chords one step at a time, and overdub into the active pattern. Set musical layouts, route controllers, and learn CC mappings for mix controls. |
| Playlist | Arrange overlapping pattern instances (with all-channel note previews and double-click to open in the Channel Rack), inline Automation Clips, and live-linked streamed Audio Clips on independent lanes with customizable lane colours (right-click header → `Rename lane...` / `Change color...` / `Reset color`) and right-edge active indicator light bars during Play. Move, trim, split, slip, fade, duplicate, or relink audio. |
| Playback and Mixer | Schedules cached tick-based pattern events with persistent ruler start points (double-click **Stop** to reset to `1:1`). Streams audio from disk and routes stereo float audio through Master and up to 125 inserts with lock-free live fader/pan updates, automatic and custom track naming, gain-controlled sends, built-in and VST3 effects, and isolated peak meters. |
| Audio Interface and Recording | Full-duplex multi-channel audio input (up to 64 channels), `Driver`/`Hybrid`/`Mixer` Playback Tracking with live RTL telemetry, Mono/Stereo Pair mixer bindings, 5 pickup taps (`EXT`/`MIX`/`FX`/`EQ`/`LVL`), Software Monitoring Gate, manual IDC, and lock-free 32-bit float WAV recording to the Playlist. |
| Metronome and Tempo Tapper | Sample-accurate metronome with 5 resident click presets, `+500c` Hermite Beat 1 accenting, `> 0 dB` soft-clipper, `1–2` bar recording precount (`Ctrl+P`), preview mixer bus routing, offline export gate, and `Ctrl+F5` Tempo Tapper with rolling $\Delta t$ averaging, `Sync`, and momentary `±2%` nudge. |
| OCTAFORM Workstation | Built-in physical-modeling GM1 workstation (`ProcessorKind::octaform = 10`) with 148 presets (128 GM1 melodic + 8 Drum Kits + 12 808 Subs), 5-view studio UI, 4-mode FFT/scope analyzer, **GM 11 kHz Cutout** notch filter, 47-key GM1 percussion map (`CH1–CH4` choke), 6-lane drum & 16-step 808 sequencers with **Send to Piano Roll**, and Standard MIDI File (`.mid`) import (`File → Import MIDI (.mid)...`). See [OCTAFORM specification](docs/OCTAFORM_SPEC.md). |
| KINETIK Drum Kit | Built-in 64-voice, 2-bank (32-pad) drum kit plugin (`ProcessorKind::kinetik = 11`) with 3 synthesized starter kits (**Kinetic Analog**, **Tight Punch**, **Deep Sub**), custom royalty-free one-shot folder import with automatic role mapping, per-pad variant dropdowns, **Unmapped / Map** review tab, `CH1–CH4` choke groups, shared `SampleBankCache` RAM deduplication, drag-and-drop WAV/folder loading, and `1234`/`QWER`/`ASDF`/`ZXCV` keyboard pad triggering. See [KINETIK specification](docs/KINETIK_SPEC.md). |
| Projects and Export | Projects retain media references, MIDI assignments, input bindings (schema v9), Channel Sampler settings (schema v10), Automation Clips (schema v11), channel/Mixer customization & C5 root note (schema v12), OCTAFORM patches (schema v13), KINETIK kits/pad maps (schema v14), and custom Playlist lane colours (schema v15). Undo and redo track session edits. **Settings → File** provides transport-aware autosave ring-buffer backups (`1–999`), **Revert to last backup**, configurable User Data folder, 30 Browser search-folder mounts, external tool CLI launching, and cache/settings resets. Musika opens older project formats and exports songs to stereo 24-bit WAV with sample-accurate automation, sampler, OCTAFORM, and KINETIK parity. |

## Play and record MIDI and audio

1. Add a sampler, Basic Synth, Hexion, OCTAFORM, KINETIK, or VST3 instrument in the Channel Rack and select it.
2. Open **Settings → MIDI** or press **F10**. Enable your controller and play a key to check the note count. Use **Rescan** after reconnecting a device. Press **Ctrl+T** to play with your computer keyboard. `Z` starts at C4 and `Q` at C5. Open **Piano input** for octave, velocity, scale, chord, and pad options.
3. Press **Ctrl+E** while paused to enter notes or chords on the Piano Roll grid. Use **Forward / tie** (`Numpad *`) to add a rest or extend held notes and **Back** (`Numpad /`) to move back a step.
4. To record a MIDI take, switch to **Pattern mode**, click **Record notes**, optionally enable **Metronome** (**Ctrl+M**) and **Recording precount** (**Ctrl+P**), then press **Play**. New notes layer into the active pattern after any precount bars. Press **Stop** to commit the take.
5. To record external audio (microphones, guitars, or hardware synths), enable your input channels and **Playback tracking** in **Settings → Audio**, select a **Mono** (`In 1`) or **Stereo Pair** (`In 1 - In 2`) input in the Mixer Track Inspector (**F9**), choose a **Recording pickup** (`EXT`, `MIX`, `FX`, `EQ`, or `LVL`) and **Software monitor** mode (`Off`, `When Armed`, `On`), arm the strip's record button, enable **Record audio**, and press **Play**. Press **Stop** to place the latency-compensated 32-bit float WAV clip on the Playlist.

Use **MIDI mappings** (**Ctrl+J**) to assign a controller to an instrument or learn channel gain, channel pan, and Master gain from hardware controls. Press **Ctrl+F5** (or right-click **BPM**) to open the **Tempo Tapper** for live tap-tempo detection, phase sync, and momentary `±2%` beatmatch nudging.

## Build and run

Use Windows x64, Visual Studio 2022 with **Desktop development with C++**, CMake 3.22 or later, and Git. The first configure downloads pinned versions of JUCE 8.0.4 and Catch2 3.7.1.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
& .\build\Musika_artefacts\Debug\Musika.exe
```

To enable Steinberg ASIO support on Windows (requires a local copy of the Steinberg ASIO SDK), pass `-DMUSIKA_ENABLE_ASIO=ON -DMUSIKA_ASIO_SDK_DIR="<path-to-asiosdk>\common"` when configuring CMake.

## Build the Windows installer

Musika uses its native C++20 / JUCE **Musika Studio Setup** installer (`MusikaSetup`) packaged with Python 3 (stdlib-only) via `scripts/pack_installer.py`. No NSIS installation is required.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DMUSIKA_BUILD_INSTALLER=ON
cmake --build build --config Release --target MusikaInstaller
Get-FileHash .\out\installer\Musika-0.9.0-Windows-x64-Setup.exe -Algorithm SHA256
python .\scripts\pack_installer.py --verify .\out\installer\Musika-0.9.0-Windows-x64-Setup.exe
```

CMake builds the Release `Musika.exe` app and the payload-free `MusikaSetup.exe` / `MusikaMaintenance.exe` stub, locates the redistributable Visual C++ runtime DLLs from the MSVC toolchain, bundles `LICENSE.txt`, `NOTICE.md`, `Licenses/*`, and optional demo projects (`Midnight Ballroom.musika`, `Pixel Plains.musika`, `Voidquake.musika` generated from `tools/generate_*.py` into `Demos\`), and invokes `scripts/pack_installer.py` to build a deterministic `payload.zip`, `manifest.json`, and self-extracting `Musika-<version>-Windows-x64-Setup.exe` with a verified `MSKPAYL1` footer and recomputed PE CheckSum.

Each tagged GitHub Release publishes **5 Windows x64 assets**:

- `Musika-<version>-Windows-x64-Setup.exe` — self-extracting Studio Setup installer
- `Musika-<version>-Windows-x64-Setup.exe.sha256` — SHA-256 checksum for Setup
- `Musika-<version>-Windows-x64-payload.zip` — deterministic update/repair payload archive
- `Musika-<version>-Windows-x64-payload.zip.sha256` — SHA-256 checksum for `payload.zip`
- `Musika-<version>-Windows-x64-manifest.json` — per-file SHA-256 manifest used by integrity Repair

Run Setup on Windows 10 or 11 x64. It installs offline under `%LOCALAPPDATA%\Programs\Musika` for the current Windows user without administrator privileges, registers `.musika` project associations, installs `MusikaMaintenance.exe`, and upgrades legacy `v0.8.0` NSIS installations in place. Launch Musika from the Start menu, or run **Modify**, **Repair**, or **Uninstall** later from **Windows Settings → Installed Apps** to open the **Maintenance Hub** (Fresh Install, GitHub-backed Update, GitHub-backed SHA-256 Integrity Repair with embedded offline fallback, and Safe Uninstall keeping user projects and settings by default). Musika runs offline and does not transmit user data or telemetry.

See the [user guide](docs/USER_GUIDE.md) for the first-song workflow, the [Musika Studio Setup specification](docs/INSTALLER_SPEC.md) for installer architecture, payload format, GitHub updater, and maintenance hub details, the [SignPath release guide](docs/SIGNPATH_RELEASE.md) for the current unsigned release workflow and future two-pass code-signing milestone, the [Workspace UI specification](docs/WORKSPACE_UI_SPEC.md) for custom window chrome, ribbon customization, audio monitoring, and theme overrides, the [Startup Loading Screen specification](docs/STARTUP_SPLASH_SPEC.md) for the theme-matched splash card and staged boot sequence, the [Piano Roll specification](docs/PIANO_ROLL_SPEC.md) for note tools, Slide/Portamento, and algorithmic transformers, the [File Settings specification](docs/FILE_SETTINGS_SPEC.md) for autosave, backups, and external tools, the [Browser specification](docs/BROWSER_SPEC.md) for its architecture and sidecar format, the [Channel Rack specification](docs/CHANNEL_RACK_SPEC.md) for row actions and customization, the [Channel Sampler specification](docs/CHANNEL_SAMPLER_SPEC.md) for sample DSP and time-stretching, the [Automation Clips specification](docs/AUTOMATION_CLIPS_SPEC.md) for spline, LFO, and formula automation, the [Hexion specification](docs/HEXION_SYNTH_SPEC.md) for synthesizer controls and DSP, the [OCTAFORM specification](docs/OCTAFORM_SPEC.md) for GM1 physical modeling, drums, 808 Sub Lab, and MIDI import, the [KINETIK specification](docs/KINETIK_SPEC.md) for the 32-pad drum kit plugin and custom one-shot folder import, the [Metronome and Tempo Tapper specification](docs/METRONOME_TAPPER_SPEC.md) for click DSP and tap-tempo behavior, the [Audio Input and Recording specification](docs/AUDIO_INPUT_SPEC.md) for external hardware routing and latency compensation, and the [changelog](CHANGELOG.md) for release history.

## Contributing

Contributions are welcome! Please read [CONTRIBUTING.md](CONTRIBUTING.md) for build setup, testing, coding conventions, and the pull request workflow, follow our [Code of Conduct](CODE_OF_CONDUCT.md) when participating in this project, and see [SECURITY.md](SECURITY.md) to report security vulnerabilities privately.

## License and third-party notices

Musika is free software licensed under the **GNU Affero General Public License v3.0 or later** (`AGPL-3.0-or-later`), Copyright (C) 2026 MusikaAudio. See [LICENSE](LICENSE) for full terms and [NOTICE.md](NOTICE.md) for third-party attributions and installed license files.

- **JUCE 8.0.4**: Used under the GNU AGPL-3.0 license (`Licenses/JUCE.md`).
- **Steinberg VST3 SDK**: Combined via JUCE under GNU GPL-3.0 (`Licenses/VST3.txt`). *VST is a registered trademark of Steinberg Media Technologies GmbH.*
- **Catch2 v3.7.1**: Boost Software License 1.0 (used exclusively for automated unit tests in `MusikaTests`, not distributed in `Musika.exe`).
- **Steinberg ASIO SDK (optional)**: Official releases are built with `MUSIKA_ENABLE_ASIO=OFF`. Steinberg's proprietary ASIO SDK is not included or redistributable with AGPL-3.0 builds; `-DMUSIKA_ENABLE_ASIO=ON` is strictly for private local builds.
