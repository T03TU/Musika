# Musika Studio Setup Installer Specification

> Applies to **Musika `0.9.0`** (`v0.9.0`) and later on Windows 10/11 x64.  
> Repository: `https://github.com/T03TU/Musika` · License: **GNU AGPL-3.0-or-later** (`Copyright (C) 2026 MusikaAudio`).

**Musika Studio Setup** (`MusikaSetup`) replaces the legacy NSIS installer with a standalone native **C++20 / JUCE 8.0.4** desktop wizard that handles fresh installation, GitHub-backed updates, SHA-256 integrity repair, and safe uninstallation with zero additional third-party dependencies (`JUCE_WEB_BROWSER=0`, `JUCE_USE_CURL=0`).

---

## 1. Architecture & Build Footprint

- **Standalone stub target:** `MusikaSetup` links only `juce::juce_gui_basics`, `juce_graphics`, `juce_core`, `juce_data_structures`, and `juce_events` plus Windows system libraries (`winhttp`, `bcrypt`, `shell32`, `ole32`, `shlwapi`, `advapi32`, `user32`, `gdi32`, `dwmapi`). It does **not** link `MusikaCore` (avoiding audio/DSP/VST3 bloat).
- **Shared assets & helpers:** Reuses `assets/musika.png` (`MusikaBranding`) and bundled `LICENSE` / `NOTICE.md` (`MusikaInstallerBranding`). OneDrive / cloud-sync detection is implemented directly in `WindowsIntegration::isCloudSyncedPath()` inside `MusikaInstallerCore` (OneDrive path/environment checks plus `FILE_ATTRIBUTE_RECALL_*`) without linking `UserDataLayout.cpp`.
- **Installed maintenance binary (`MusikaMaintenance.exe`):** A payload-free copy of `MusikaSetup.exe` is bundled *inside* `payload.zip` and extracted to `$INSTDIR\MusikaMaintenance.exe`. When future two-pass code signing is enabled, this preserves its pristine Pass-1 Authenticode signature instead of slicing the prefix off a Pass-2-signed `Setup.exe`.

---

## 2. Design Aesthetic & 4-Mode Maintenance Hub

The wizard uses Musika's dark studio DAW aesthetic with full keyboard navigation (`Enter`, `Esc`, `Tab`, arrow keys, and visible focus rings):

- **Window chrome:** `900×600 px` rounded (`16 px`) window, `44 px` custom title bar, ambient harmonic sine waves, `236 px` left sidebar (animated icon ring shimmer, `MUSIKA` wordmark, version tag, glowing active mode pill, vertical step indicator, bottom system card), scrollable content viewport, and `62 px` footer bar.
- **Color palette:** `#05080c` / `#080c11` / `#0b1118` / `#0f161f` / `#151f2b` / `#1b2837` / `#1e2c3d` / `#2b3e54`, text `#edf3fa` / `#9fb0c3` / `#66788d`, accents cyan `#00e5ff`, lime `#a3ff12`, amber `#f59e0b`, and coral `#ff4d6d`.
- **2×2 Maintenance Hub** with smart auto-highlight (not installed → **Install**; update available → **Update**; up-to-date → **Repair**) plus a **Check for updates** refresh button and inline GitHub status pill:

| Mode | Wizard Steps | Summary |
| --- | --- | --- |
| **Install** | 5 steps | Welcome & **GNU AGPL-3.0-or-later** license (`LICENSE` + `NOTICE.md`), install directory & User Data path (with inline **OneDrive warning badge**), options (`.musika` association, Start Menu shortcut, optional demo projects), progress & terminal log drawer, finish/launch. |
| **Update** | 4 steps | Release check & changelog summary from GitHub (`releases/latest`), optional pre-update config backup, streaming `payload.zip` download/verify/atomic apply, finish. |
| **Repair** | 3 steps | Diagnostic integrity table (`ok`, `missing`, `corrupted`, `outdated`) comparing `$INSTDIR` against `manifest.json`, optional cache rebuild (`browser_state.json` + `plugins.xml`), repair & summary. |
| **Uninstall** | 3 steps | Scope selection (**Keep user projects, recordings & presets** checked by default), removal progress & log drawer, completion summary. |

Interactive overlays include a **Pause / Resume / Cancel** confirmation modal and a **File-Locked** recovery modal (**Retry** / **Skip** / **Cancel**).

---

## 3. Payload Contents & `manifest.json` Schema

### Real Payload Contents

| Destination | Contents |
| --- | --- |
| `$INSTDIR\` | `Musika.exe`, `MusikaMaintenance.exe`, MSVC x64 redistributable runtime DLLs, `LICENSE.txt`, `NOTICE.md`, `manifest.json` |
| `$INSTDIR\Licenses\` | `JUCE.md`, `VST3.txt`, `FLAC.txt`, `Ogg Vorbis.txt`, `JPEG.txt`, `libpng.txt`, `zlib.txt`, `HarfBuzz.txt`, `SheenBidi.txt` |
| `$INSTDIR\Demos\` *(optional)* | `Midnight Ballroom.musika`, `Pixel Plains.musika`, `Voidquake.musika` (generated from `tools/generate_midnight_ballroom.py`, `tools/generate_pixel_plains.py`, and `tools/generate_voidquake.py`; autosave backup files are never bundled) |

### `manifest.json` Schema

Published standalone as `Musika-<ver>-Windows-x64-manifest.json` and embedded inside `payload.zip`:

```json
{
  "version": "0.9.0",
  "platform": "windows-x64",
  "generatedUtc": "2026-01-01T00:00:00Z",
  "files": [
    {
      "path": "Musika.exe",
      "component": "core",
      "size": 0,
      "sha256": "<64-char lowercase hex>"
    }
  ]
}
```

- Paths use forward slashes relative to `$INSTDIR` and are validated against zip-slip traversal (`..`, absolute paths, drive prefixes, control characters, NTFS alternate data streams `:`, reserved Windows names, and backslash escapes) before extraction or repair.
- `component` classifies entries as `"core"` (app, `MusikaMaintenance.exe`, runtime DLLs, licenses) or `"demos"` (optional `.musika` demo projects under `Demos/`).

---

## 4. Self-Extracting `MSKPAYL1` Overlay & PE64 SignPath Compatibility

`Musika-<ver>-Windows-x64-Setup.exe` concatenates (note: SignPath code signing is currently inactive as a future milestone, so published installers omit the optional `WIN_CERTIFICATE` overlay):

```text
[ unsigned MusikaSetup.exe PE stub ]
[ deterministic Musika-<ver>-Windows-x64-payload.zip ]
[ 64-byte MSKPAYL1 footer ]
[ optional SignPath Pass-2 WIN_CERTIFICATE Authenticode overlay ]
```

### Fixed 64-Byte Footer Layout (Little-Endian)

| Offset | Size | Field | Description |
| --- | --- | --- | --- |
| `0` | `8` | `magic` | ASCII `"MSKPAYL1"` |
| `8` | `8` | `payloadOffset` | Byte offset where `payload.zip` starts |
| `16` | `8` | `payloadSize` | Byte length of `payload.zip` |
| `24` | `4` | `formatVersion` | Footer format version (`1`) |
| `28` | `4` | `flags` | Bit flags (`0` reserved) |
| `32` | `32` | `payloadSha256` | Raw SHA-256 digest of `payload.zip` bytes |

### PE64 `IMAGE_DIRECTORY_ENTRY_SECURITY` Handling

SignPath Pass 2 **appends** the Authenticode `WIN_CERTIFICATE` blob *after* the 64-byte footer. To read the payload identically from both unsigned and Pass-2-signed installers:

1. Parse `IMAGE_NT_HEADERS64.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_SECURITY]`.
2. If `VirtualAddress` is non-zero and strictly within file bounds, locate the logical overlay end before the trailing `WIN_CERTIFICATE` table (accounting for `0–7` zero-byte Authenticode alignment padding before `WIN_CERTIFICATE`); otherwise set `overlayEnd = fileSize`.
3. Read the 64-byte footer from `[overlayEnd - 64, overlayEnd)`.
4. Verify `magic == "MSKPAYL1"`, check `payloadOffset + payloadSize == overlayEnd - 64`, and verify `SHA-256(payloadBytes) == payloadSha256` via Windows CNG (`bcrypt`).

`scripts/pack_installer.py` builds the deterministic zip, writes the `MSKPAYL1` footer, and **recomputes the PE optional header `CheckSum`** after appending the overlay so `signtool`, SignPath, and AV scanners accept the binary cleanly. Post-signing verification runs both `cmake/VerifySignPath.ps1` and `scripts/pack_installer.py --verify`.

---

## 5. GitHub Releases Integration

All network operations use `WinHTTP` (TLS 1.2+, streaming byte progress, atomic pause/cancel, following `301`/`302`/`307`/`308` redirects to `objects.githubusercontent.com`) behind an injectable `HttpClient` interface for Catch2 unit testing.

- **Headers:** `User-Agent: MusikaSetup/<ver>`, `Accept: application/vnd.github+json`
- **Endpoints:**
  - Latest release (Update check): `GET https://api.github.com/repos/T03TU/Musika/releases/latest`
  - Specific version tag (Repair of installed version): `GET https://api.github.com/repos/T03TU/Musika/releases/tags/v<ver>`

### Published Windows Release Assets (5 per tag)

1. `Musika-<ver>-Windows-x64-Setup.exe`
2. `Musika-<ver>-Windows-x64-Setup.exe.sha256`
3. `Musika-<ver>-Windows-x64-payload.zip`
4. `Musika-<ver>-Windows-x64-payload.zip.sha256`
5. `Musika-<ver>-Windows-x64-manifest.json`

### Verification, Offline Fallback & Error Handling

- Update and Repair fetch only `payload.zip`, `payload.zip.sha256`, and `manifest.json` rather than re-running a nested installer.
- `payload.zip` is SHA-256 verified against `.sha256` **before** opening, validated against zip-slip canonical containment, and checked per file against `manifest.json`.
- **Offline Repair fallback:** When GitHub is unreachable or offline, if the running executable embeds a payload whose version matches the installed version, Repair offers to verify and restore from the embedded payload and surfaces an offline indicator pill.
- **Error reporting:** Displays actionable messages for offline networks, TLS errors, HTTP `403`/`429` GitHub API rate limits (surfacing `X-RateLimit-Reset`), and HTTP `404` unpublished tags.

---

## 6. Windows Integration, Registry & CLI

### Registry Keys (Current User — No Admin Required)

Default install directory: `%LOCALAPPDATA%\Programs\Musika`  
Start Menu shortcut: `%APPDATA%\Microsoft\Windows\Start Menu\Programs\Musika.lnk`  
Default user data folder: `%USERPROFILE%\Documents\Musika\` (`Audio\Recorded`, `Audio\Rendered`, `Projects\Backup`, `Projects\Templates`, `Presets`)

- **Uninstall / Installed Apps key:** `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Musika`

| Value | Data |
| --- | --- |
| `DisplayName` | `Musika` |
| `DisplayVersion` | e.g., `0.9.0` |
| `Publisher` | `MusikaAudio` |
| `URLInfoAbout` | `https://github.com/T03TU/Musika` |
| `DisplayIcon` | `"$INSTDIR\Musika.exe,0"` |
| `InstallLocation` | `$INSTDIR` |
| `UserDataLocation` | Selected user data root (persisted for Repair/Update/Uninstall) |
| `EstimatedSize` | DWORD total size in KB |
| `UninstallString` | `"$INSTDIR\MusikaMaintenance.exe" --mode=uninstall` |
| `QuietUninstallString` | `"$INSTDIR\MusikaMaintenance.exe" --mode=uninstall --silent` |
| `ModifyPath` | `"$INSTDIR\MusikaMaintenance.exe" --mode=hub` |
| `RepairPath` | `"$INSTDIR\MusikaMaintenance.exe" --mode=repair` |
| `NoModify` | `0` |
| `NoRepair` | `0` |

- **`.musika` project file association:** ProgID `Musika.Project` (`"Musika Project"`) under `HKCU\Software\Classes\Musika.Project` (`DefaultIcon`, `shell\open\command` = `"$INSTDIR\Musika.exe" "%1"`) and `HKCU\Software\Classes\.musika\OpenWithProgids\Musika.Project` (matching `src/ProjectFileAssociation.cpp`), followed by `SHChangeNotify`.

### CLI Flags

| Flag | Purpose |
| --- | --- |
| `--mode=hub\|install\|update\|repair\|uninstall` | Open directly in the specified mode |
| `--silent` or `/S` | Run unattended without interactive prompts |
| `--uninstall` | Shorthand for `--mode=uninstall` |
| `--install-dir=<path>` | Override destination install directory |
| `--user-data-dir=<path>` | Override user data root directory |
| `--no-launch` | Do not launch `Musika.exe` upon completion |
| `--target-dir=<path>` | Target `$INSTDIR` when running from a `%TEMP%` maintenance copy |
| `--delete-self` | Clean up the temporary `%TEMP%` maintenance binary after exit |

### Self-Copy Temp Maintenance Unlocking

When `MusikaMaintenance.exe` is launched from inside `$INSTDIR` in `update` or `uninstall` mode:

1. Copies itself to `%TEMP%\MusikaMaintenance-<pid>.exe`.
2. Relaunches the temp copy with `--target-dir="$INSTDIR" --delete-self` (forwarding mode/options).
3. Exits immediately so `$INSTDIR\MusikaMaintenance.exe` can be replaced or removed without rebooting.
4. On exit, the temp copy schedules self-deletion via a detached `CREATE_NO_WINDOW` `cmd.exe /c` command.

---

## 7. Legacy Upgrade & Safety Guarantees

- **Legacy NSIS `v0.8.0` in-place upgrade:** Detects existing `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Musika` entries lacking `manifest.json` (or containing `Uninstall.exe`). On Install-over, Update, or Repair, upgrades in place, removes obsolete `$INSTDIR\Uninstall.exe`, writes `manifest.json` and `MusikaMaintenance.exe`, and updates `NoModify=0` / `NoRepair=0`.
- **Pre-update configuration backup:** Before updating (enabled by default, optional checkbox), backs up `%APPDATA%\Musika\{workspace.xml,config.json,plugins.xml,browser_state.json}` to `<userDataPath>\Projects\Backup\Installer-<ver>-<timestamp>\`.
- **Repair cache reset:** Optional cache reset during Repair clears only `%APPDATA%\Musika\browser_state.json` and `%APPDATA%\Musika\plugins.xml`; `workspace.xml` and `config.json` are preserved.
- **User data protection:** User projects, recordings, templates, and presets under `<userDataPath>` are **never** overwritten or removed during Install, Update, or Repair. Uninstall defaults to `keepUserData = true` and never queues any path under `<userDataPath>` when enabled.
- **Atomic commit & rollback:** Files stage to `<dest>.musika-tmp`; replaced binaries are backed up under `<instdir>\.musika-rollback\` prior to rename-swap. On any write failure, committed files roll back cleanly; on success, `.musika-rollback\` is deleted.
- **Obsolete file cleanup:** Removal of obsolete files during Update/Repair is strictly scoped inside `$INSTDIR`.
