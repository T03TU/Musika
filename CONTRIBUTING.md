# Contributing to Musika

Thank you for your interest in contributing to **Musika**! Musika is a Windows-first, open-source digital audio workstation for sample-based music built with C++20 and JUCE 8.0.4.

By participating in this project, you agree to abide by our [Code of Conduct](CODE_OF_CONDUCT.md).

## Ways to Contribute

- **Report bugs** with clear reproduction steps and audio environment details.
- **Suggest features or UX improvements** via GitHub Issues before starting large changes.
- **Improve documentation** in [README.md](README.md) or the specification docs under `docs/`.
- **Write or expand tests** in `tests/` using Catch2 v3.7.1.
- **Fix bugs or implement features** in the audio engine, built-in instruments/effects, UI, storage, or installer.
- **Improve demo generators and packaging scripts** in `tools/` and `scripts/`.

## Reporting Bugs and Suggesting Features

Before opening a new issue, search existing [GitHub Issues](https://github.com/T03TU/Musika/issues) to avoid duplicates.

> **Security vulnerabilities:** Please do **not** report security issues in public GitHub Issues. Follow [SECURITY.md](SECURITY.md) for private reporting instructions.

When reporting a bug, please include:

- **Musika version** (e.g., `0.9.0`, or Git commit hash if built from source).
- **Operating system** (Windows 10 or 11 build/version).
- **Audio setup** (audio device, driver mode such as WASAPI, sample rate, and buffer size).
- **Plugin details** (name, version, and format if the issue involves a VST3 instrument or effect).
- **Steps to reproduce**, plus **expected vs. actual behavior**.
- **Screenshots, logs, or minimal `.musika` projects** if helpful — please do **not** upload private credentials, personal data, or copyrighted audio samples.

For feature requests, describe the musical workflow problem you are trying to solve, how you expect the feature to interact with existing controls, and any backward-compatibility considerations.

## Development Environment

### Prerequisites

- **Windows 10 or 11 (x64)**
- **Visual Studio 2022** with the *Desktop development with C++* workload
- **CMake 3.22 or later**
- **Git**
- **Python 3** (standard library only — used for demo project generation and installer packaging)

The first CMake configure automatically downloads pinned versions of **JUCE 8.0.4** and **Catch2 v3.7.1** via `FetchContent`.

## Building, Running, and Testing

```powershell
# Configure (Visual Studio 2022, x64)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64

# Generate optional gitignored demo projects required by SampleProjectTests
python scripts/pack_installer.py --generate-demos samples

# Build app and unit tests
cmake --build build --config Debug

# Run the Catch2 test suite
ctest --test-dir build -C Debug --output-on-failure

# Launch Musika
& .\build\Musika_artefacts\Debug\Musika.exe
```

### Optional: Building the Windows Installer

The native **Musika Studio Setup** installer (`MusikaSetup` / `MusikaMaintenance`) is packaged with `scripts/pack_installer.py`:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DMUSIKA_BUILD_INSTALLER=ON
cmake --build build --config Release --target MusikaInstaller
Get-FileHash .\out\installer\Musika-0.9.0-Windows-x64-Setup.exe -Algorithm SHA256
python .\scripts\pack_installer.py --verify .\out\installer\Musika-0.9.0-Windows-x64-Setup.exe
```

See [docs/INSTALLER_SPEC.md](docs/INSTALLER_SPEC.md) and [docs/SIGNPATH_RELEASE.md](docs/SIGNPATH_RELEASE.md) for installer architecture, release packaging, and the future code-signing milestone.

### Windows Build Tips

- **Locked executable (`LNK1168`):** Close any running `Musika.exe` process before rebuilding so the linker can overwrite the canonical binary. Do not work around `LNK1168` by writing alternate executable names.
- **Shared header changes:** Prefer `cmake --build build --config Debug` (or `Release`) so dependency tracking rebuilds every affected translation unit. If you invoke `msbuild` directly after editing a shared header, remove stale project `.obj` files (keeping `juce_*.obj`) before linking to avoid struct-layout mismatches.
- **Steinberg ASIO SDK:** Official releases are built with `MUSIKA_ENABLE_ASIO=OFF`. Because Steinberg's proprietary ASIO SDK cannot be redistributed with `AGPL-3.0-or-later` builds, `-DMUSIKA_ENABLE_ASIO=ON` is strictly for private, local, non-redistributed builds. Never commit ASIO SDK files or submit pull requests that require ASIO to build or pass tests.

## Repository Layout

```mermaid
flowchart LR
    UI["src/ui/ (Editors, Ribbon, Workspace)"] --> Core["MusikaCore"]
    Core --> Engine["src/engine/ (Sequencer, AudioEngine, DSP)"]
    Core --> Synths["src/hexion/, src/octaform/, src/kinetik/"]
    Core --> Plugins["src/plugins/ (VST3 & Built-in Effects)"]
    Core --> Storage["src/storage/ (ProjectSerializer, WAV/MIDI)"]
    Installer["src/installer/ (MusikaSetup / Maintenance)"] --> Scripts["scripts/pack_installer.py"]
    Tests["tests/ (Catch2 MusikaTests)"] --> Core
    Tests --> Installer
```

| Path | Contents |
| --- | --- |
| `src/engine/` | Transport, sequencer, metronome, tempo tapper, audio engine & recorder, live MIDI, sampler DSP/cache, automation clips, project model & undo history, disk streaming. |
| `src/hexion/` | Hexion synthesizer patch, DSP engine, and effects. |
| `src/octaform/` | OCTAFORM GM1 physical-modeling workstation catalog, patch, engine, and effects. |
| `src/kinetik/` | KINETIK 32-pad drum kit patch, one-shot folder importer, shared sample bank cache, and engine. |
| `src/plugins/` | VST3 hosting, built-in effect DSP, plugin manager, and plugin window helpers. |
| `src/storage/` | Project serialization, SMF `.mid` import, WAV export, file settings, backup scheduler/store, user data layout, external tools, and browser `.nfo` sidecars. |
| `src/ui/` | Main window, custom title bar, startup splash, modular ribbon, audio monitor, theme system, Browser, Channel Rack, Piano Roll, Playlist, Mixer, and native editors. |
| `src/installer/` | Native `MusikaSetup` / `MusikaMaintenance` installer core, payload archive, manifest, GitHub updater, Windows integration, and wizard UI. |
| `tests/` | Catch2 v3.7.1 unit and component tests (`MusikaTests`). |
| `scripts/` | `pack_installer.py` — deterministic payload packer, demo generator runner, and `MSKPAYL1` verifier. |
| `tools/` | Python 3 stdlib-only demo project generators (`generate_*.py`). |
| `cmake/` | `WindowsInstaller.cmake` and `VerifySignPath.ps1`. |
| `packaging/signpath/` | SignPath artifact configuration XML files. |
| `docs/` | Feature specs, [user guide](docs/USER_GUIDE.md), [installer spec](docs/INSTALLER_SPEC.md), and [SignPath release guide](docs/SIGNPATH_RELEASE.md). |
| `.github/workflows/` | Automated Windows release workflow with optional SignPath signing (`release-windows.yml`). |

## Coding, DSP, and Quality Standards

- **Language & style:** Follow existing **C++20 / JUCE 8.0.4** idioms, naming, and formatting. Keep scripts in `scripts/` and `tools/` **Python 3 stdlib-only**.
- **Real-time audio thread safety:** Do not allocate memory, take blocking locks, perform file I/O, or throw exceptions on the audio thread. Follow the lock-free atomic and snapshot patterns used in `Sequencer` and `AudioEngine`.
- **Clean shutdown:** Ensure background threads (e.g., `std::jthread`), child/detached windows, and audio device handles terminate cleanly with no lingering `Musika.exe` processes on exit.
- **Project schema compatibility:** Keep `.musika` loading backward compatible with older project schemas. Only bump the schema version when necessary, only serialize newer versions when the new feature is actually used, and cover round-trips in [tests/ProjectSerializerTests.cpp](tests/ProjectSerializerTests.cpp).
- **Dependencies:** Avoid adding new third-party dependencies unless discussed in an issue first. Any new dependency must be compatible with `AGPL-3.0-or-later` and documented in [NOTICE.md](NOTICE.md).
- **Asset & repository hygiene:** Do not commit build artifacts, large binaries, copyrighted audio/samples, or gitignored generated files (`*.musika`, `*.wav`, `/assets/drums`).

## Licensing and SPDX Headers

Musika is licensed under the **GNU Affero General Public License v3.0 or later** (`AGPL-3.0-or-later`). See [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for full details.

Contributions are accepted under the project's outbound license (**inbound = outbound**: `AGPL-3.0-or-later`), with no Contributor License Agreement (CLA) required. By submitting a pull request, you confirm that you have the right to contribute the work under `AGPL-3.0-or-later`.

Include the matching SPDX license header at the top of every new source file:

- **C++ (`.h`, `.cpp`):**
  ```cpp
  // SPDX-License-Identifier: AGPL-3.0-or-later
  // Copyright (C) 2026 MusikaAudio
  ```
- **Python, CMake, PowerShell (`.py`, `.cmake`, `.ps1`):**
  ```python
  # SPDX-License-Identifier: AGPL-3.0-or-later
  # Copyright (C) 2026 MusikaAudio
  ```

## Pull Request Workflow

1. **Fork & branch** from `main` using descriptive branch names:
   - `feature/<short-topic>` for new features or enhancements
   - `bugfix/<short-topic>` or `fix/<short-topic>` for bug fixes
2. **Keep commits focused** and follow the repository's Conventional Commits style (e.g., `feat(ui): ...`, `feat(engine): ...`, `fix(audio): ...`, `fix(installer): ...`, `test: ...`, `docs: ...`, `ci(release): ...`).
3. **Add or update tests** in `tests/` for behavioral changes and verify `ctest --test-dir build -C Debug --output-on-failure` passes locally.
4. **Update documentation** when changing user-facing behavior:
   - Relevant specification doc under `docs/`
   - [README.md](README.md) if top-level capabilities or build steps change
   - `## Unreleased` section in [CHANGELOG.md](CHANGELOG.md) for notable features or fixes
5. **Open a pull request** against `main` summarizing:
   - What changed and why
   - How it was tested (unit tests run and manual Windows checks performed)
   - Any screenshots or schema/compatibility notes

> **Note on CI & Releases:** Currently [.github/workflows/release-windows.yml](.github/workflows/release-windows.yml) runs on `v*` tag pushes and manual `workflow_dispatch` (there is no automatic PR CI check yet), so please run the full local build and `ctest` suite before opening a PR. Official releases are built and published unsigned by project maintainers (SignPath Foundation code signing is a future milestone pending community adoption); see [docs/SIGNPATH_RELEASE.md](docs/SIGNPATH_RELEASE.md).
