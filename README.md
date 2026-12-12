# Musika 0.5.0

Musika is a Windows-first digital audio workstation for sample-based music. It uses C++20 and JUCE for the desktop interface, audio devices, and media decoding.

[Download Musika 0.5.0 for Windows x64](https://github.com/T03TU/Musika/releases/download/v0.5.0/Musika-0.5.0-Windows-x64-Setup.exe)

Run Setup on Windows 10 or 11 x64, then open **Musika** from the Start menu. See [GitHub Releases](https://github.com/T03TU/Musika/releases) for release notes and checksums.

> **Note:** The current `0.5.0` installer is unsigned while Musika’s [SignPath Foundation](https://signpath.org/) open-source code-signing application is under review. See [Code signing policy](#code-signing-policy) below and verify the release checksum on [GitHub Releases](https://github.com/T03TU/Musika/releases).

| Component | Implementation |
| --- | --- |
| Browser | Owner-drawn 6-tab Browser (`ALL`, `PROJECT`, `PLUGINS`, `PRESETS`, `SOUNDS`, `STARRED`) unifying sample/preset/project folders with live `Current project` state and `Recent files`, left-edge micro-scrollbar, visual plugin & `.nfo`/`.png` thumbnails, tag/substring search, reactive metadata & waveform scrubber, and drag and drop into the Rack, Playlist, and Mixer. |
| Channel Rack and Piano Roll | Share sampler, Basic Synth, Hexion, and VST3 instrument channels across reusable patterns of up to 16 bars. Edit steps, notes, snap, and velocities. |
| MIDI and typing piano | Play instruments from USB MIDI or a QWERTY keyboard, enter notes and chords one step at a time, and overdub into the active pattern. Set musical layouts, route controllers, and learn CC mappings for mix controls. |
| Playlist | Arrange overlapping pattern instances and streamed audio clips on independent lanes. Move, trim, split, slip, fade, duplicate, or relink audio. |
| Playback and Mixer | Schedules events from tick-based patterns. Streams audio from disk and routes stereo float audio through Master and up to 125 inserts with gain-controlled sends, built-in and VST3 effects, and peak meters. |
| Metronome and Tempo Tapper | Sample-accurate metronome with 5 resident click presets, `+500c` Hermite Beat 1 accenting, `> 0 dB` soft-clipper, `1–2` bar recording precount (`Ctrl+P`), preview mixer bus routing, offline export gate, and `Ctrl+F5` Tempo Tapper with rolling $\Delta t$ averaging, `Sync`, and momentary `±2%` nudge. |
| Projects and Export | Projects retain media references, MIDI assignments, and mix settings. Undo and redo track session edits. Musika opens older project formats and exports songs to stereo 24-bit WAV. |

## Play and record notes

1. Add a sampler, Basic Synth, Hexion, or VST3 instrument in the Channel Rack and select it.
2. Open **Settings → MIDI** or press **F10**. Enable your controller and play a key to check the note count. Use **Rescan** after reconnecting a device. Press **Ctrl+T** to play with your computer keyboard. `Z` starts at C4 and `Q` at C5. Open **Piano input** for octave, velocity, scale, chord, and pad options.
3. Press **Ctrl+E** while paused to enter notes or chords on the Piano Roll grid. Use **Forward / tie** (`Numpad *`) to add a rest or extend held notes and **Back** (`Numpad /`) to move back a step.
4. To record a live take, switch to **Pattern mode**, click **Record notes**, optionally enable **Metronome** (**Ctrl+M**) and **Recording precount** (**Ctrl+P**), then press **Play**. New notes layer into the active pattern after any precount bars. Press **Stop** to commit the take.

Use **MIDI mappings** (**Ctrl+J**) to assign a controller to an instrument or learn channel gain, channel pan, and Master gain from hardware controls. Press **Ctrl+F5** (or right-click **BPM**) to open the **Tempo Tapper** for live tap-tempo detection, phase sync, and momentary `±2%` beatmatch nudging.

## Build and run

Use Windows x64, Visual Studio 2022 with **Desktop development with C++**, CMake 3.22 or later, and Git. The first configure downloads pinned versions of JUCE 8.0.4 and Catch2 3.7.1.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
& .\build\Musika_artefacts\Debug\Musika.exe
```

## Build the Windows installer

Install [NSIS](https://nsis.sourceforge.io/Download) on the build machine or extract its portable ZIP. Run the following from the repository root in PowerShell. Adjust the path to your copy of `makensis.exe`.

```powershell
$nsis = 'C:\Program Files (x86)\NSIS\makensis.exe'
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -D MUSIKA_BUILD_INSTALLER=ON "-DMUSIKA_MAKENSIS=$nsis"
cmake --build build --config Release --target MusikaInstaller
Get-FileHash .\out\installer\Musika-0.5.0-Windows-x64-Setup.exe -Algorithm SHA256
```

CMake builds the Release app, locates the redistributable Visual C++ runtime DLLs from the MSVC toolchain, and generates the list of files to install and uninstall. NSIS uses that list, the Musika icon, and the CMake project version to create `out/installer/Musika-<version>-Windows-x64-Setup.exe`. Local builds produce an unsigned setup executable.

For signed official releases (once [SignPath Foundation](https://signpath.org/) approval is granted), see the [automated SignPath release workflow guide](docs/SIGNPATH_RELEASE.md) (implemented in [`.github/workflows/release-windows.yml`](.github/workflows/release-windows.yml)) or configure locally with `-DMUSIKA_USE_SIGNPATH=ON -DMUSIKA_VERIFY_SIGNPATH=ON`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DMUSIKA_BUILD_INSTALLER=ON -DMUSIKA_USE_SIGNPATH=ON -DMUSIKA_VERIFY_SIGNPATH=ON "-DMUSIKA_MAKENSIS=$nsis"
cmake --build build --config Release --target MusikaInstallerStageUnsigned
# Sign out/installer/signpath/unsigned/Musika.exe and Uninstall.exe via SignPath into out/installer/signpath/signed/
cmake --build build --config Release --target MusikaInstaller
# Sign out/installer/Musika-0.5.0-Windows-x64-Setup.exe via SignPath, then verify all signatures
cmake --build build --config Release --target MusikaInstallerVerifySignPath
```

### Code signing policy

Free code signing via [SignPath.io](https://signpath.io/) with a certificate by [SignPath Foundation](https://signpath.org/) is currently **pending open-source application approval** (the current `0.5.0` release is unsigned). Once approved, official releases will follow this policy:

- **Signed artifacts:** Signed release builds cover `Musika.exe`, `Uninstall.exe`, and `Musika-<version>-Windows-x64-Setup.exe`. Redistributable Microsoft Visual C++ runtime DLLs retain their upstream Microsoft signatures.
- **Privacy:** Musika runs offline and does not transmit user data or telemetry.
- **Approvals:** Build submissions and release signing approvals are restricted to the repository maintainer (`T03TU`).

Run Setup on Windows 10 or 11 x64. It installs offline under `%LOCALAPPDATA%\Programs\Musika` for the current Windows user without administrator privileges. Launch Musika from the Start menu. Close Musika before running Setup again to update it or removing it through **Settings → Apps**. The uninstaller removes the installed files, Start menu shortcut, and installer-owned project file registration. Projects, samples, and app settings are kept.

See the [user guide](docs/USER_GUIDE.md) for the first-song workflow, the [Browser specification](docs/BROWSER_SPEC.md) for its architecture and sidecar format, the [Hexion specification](docs/HEXION_SYNTH_SPEC.md) for synthesizer controls and DSP, the [Metronome and Tempo Tapper specification](docs/METRONOME_TAPPER_SPEC.md) for click DSP and tap-tempo behavior, and the [changelog](CHANGELOG.md) for release history. Automation, direct Song-mode recording, and time-stretching are future milestones.
