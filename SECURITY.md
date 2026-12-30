# Security Policy

Thank you for helping keep **Musika** and its users safe. Musika is an open-source, Windows-first digital audio workstation licensed under `AGPL-3.0-or-later`.

## Supported Versions

Only the **latest release** receives security fixes. Older versions—including legacy NSIS installers (`v0.8.0` and earlier)—are unsupported; users should upgrade to the latest release from [GitHub Releases](https://github.com/T03TU/Musika/releases).

| Version | Supported |
| --- | --- |
| `0.9.x` (latest: `0.9.0`) | Yes |
| `<= 0.8.x` | No |

## Reporting a Vulnerability

**Please do not report security vulnerabilities through public GitHub Issues, pull requests, or discussions.**

Use one of the following private channels instead:

1. **GitHub Private Vulnerability Reporting (preferred):** Submit a report directly via [GitHub Security Advisories](https://github.com/T03TU/Musika/security/advisories/new).
2. **Email:** Send a report to the project maintainers at **[toetu.lafoai@sagacitydev.com](mailto:toetu.lafoai@sagacitydev.com)** with a clear subject line such as `[SECURITY] <short summary>`.

To help us reproduce and triage the issue quickly, please include:

- **Affected version** (e.g., `0.9.0`, or the Git commit hash if built from source).
- **Environment details** (Windows 10/11 build, audio driver mode, and installer vs. source build).
- **Affected component** (e.g., `Musika.exe`, project/MIDI/audio parser, `ExternalTools`, `MusikaSetup` / `MusikaMaintenance.exe`, or release packaging).
- **Steps to reproduce** or a minimal proof-of-concept file/script.
- **Expected impact** (e.g., crash, memory corruption, arbitrary code execution, path traversal, or integrity bypass).
- **Attribution & disclosure preference** (whether you would like to be credited in release notes/advisories and any timing constraints).

Please do **not** include private credentials, personal data, or copyrighted audio samples in your report.

## Response and Coordinated Disclosure

Musika is maintained on a best-effort basis without a dedicated 24/7 security team. We aim for the following response targets:

- **Acknowledgment:** Within **5 business days**.
- **Initial triage and assessment:** Within **14 days**, including confirmation of whether the issue is reproducible and in scope.
- **Remediation and release:** Prioritized based on severity and exploitability. Fixes are shipped in a new release on [GitHub Releases](https://github.com/T03TU/Musika/releases) and documented in [CHANGELOG.md](CHANGELOG.md).
- **Coordinated disclosure:** We follow a **90-day** coordinated disclosure window from initial report, with flexibility to adjust earlier or later by mutual agreement once a fix is available.

If you would like credit for a valid, previously unknown vulnerability, we are happy to acknowledge you in the security advisory and release notes.

## Scope

### In Scope

Vulnerabilities in first-party Musika code, installer/updater tooling, and release automation, including:

- **Core DAW engine and UI** (`Musika.exe`): memory safety issues, crashes indicating exploitable corruption, or arbitrary code execution triggered by untrusted inputs.
- **Untrusted file and media parsing**: `.musika` project loading ([ProjectSerializer.cpp](src/storage/ProjectSerializer.cpp)), Standard MIDI `.mid` import ([MidiImporter.cpp](src/storage/MidiImporter.cpp)), audio/image decoding through JUCE, browser `.nfo`/`.png` sidecars ([NfoSidecar.cpp](src/storage/NfoSidecar.cpp)), KINETIK custom drum kit folder import ([KitImporter.cpp](src/kinetik/KitImporter.cpp)), and `workspace.xml` / config parsing.
- **External process launching and OS integration**: argument construction and quoting in [ExternalTools.cpp](src/storage/ExternalTools.cpp), `.musika` file associations (`HKCU\Software\Classes\Musika.Project` in [ProjectFileAssociation.cpp](src/ProjectFileAssociation.cpp)), and CLI flag handling in [Main.cpp](src/Main.cpp) (`--scan-vst3`, `--register-file-types`).
- **Installer, updater, and maintenance hub** (`MusikaSetup` / `MusikaMaintenance.exe`): `MSKPAYL1` footer and PE overlay parsing, zip-slip / NTFS alternate data stream / path traversal defenses, and SHA-256 verification ([PayloadArchive.cpp](src/installer/PayloadArchive.cpp)); WinHTTP TLS 1.2/1.3 and HTTPS-only redirect enforcement ([GitHubUpdater.cpp](src/installer/GitHubUpdater.cpp)); install/repair/uninstall path confinement, atomic swap/rollback, and `%TEMP%\MusikaMaintenance-<pid>.exe` self-copy relaunch safety ([InstallEngine.cpp](src/installer/InstallEngine.cpp), [WindowsIntegration.cpp](src/installer/WindowsIntegration.cpp)).
- **Release and packaging supply chain**: [pack_installer.py](scripts/pack_installer.py), [VerifySignPath.ps1](cmake/VerifySignPath.ps1), [.github/workflows/release-windows.yml](.github/workflows/release-windows.yml), and artifact definitions under [packaging/signpath/](packaging/signpath/).

### Out of Scope

- **Third-party VST3 plugins:** User-installed VST3 plugins are native binaries loaded in-process with the user's privileges and are not sandboxed by Musika. Please report vulnerabilities inside third-party plugins directly to their respective vendors. (Issues in Musika's own VST3 host integration *are* in scope.)
- **Private ASIO builds:** Official releases are built with `MUSIKA_ENABLE_ASIO=OFF`. Issues specific to private local builds compiled with `-DMUSIKA_ENABLE_ASIO=ON` and an external Steinberg ASIO SDK are out of scope unless they also affect official builds.
- **Unsigned installer warnings (SignPath is a future milestone):** As documented in [README.md](README.md) and [docs/SIGNPATH_RELEASE.md](docs/SIGNPATH_RELEASE.md), official Windows installers are currently unsigned because Musika's initial SignPath Foundation application was declined pending further community adoption; code signing is a future milestone. Windows SmartScreen warnings alone are not considered a vulnerability.
- **Same-privilege local tampering:** Attacks that require an attacker to already modify binaries, configuration files, or user-configured external tool entries under the victim's own Windows account.
- **Unverified or non-actionable reports:** Automated scanner output without a working proof of concept, social engineering, phishing, or denial-of-service attempts against GitHub infrastructure.

### Third-Party Dependencies

Musika statically or dynamically integrates third-party libraries listed in [NOTICE.md](NOTICE.md), including **JUCE 8.0.4**, the **Steinberg VST3 SDK**, **FLAC**, **Ogg Vorbis**, **Independent JPEG Group (`jpeglib`)**, **libpng**, **zlib**, **HarfBuzz**, **SheenBidi**, and the **Microsoft Visual C++ Redistributable Runtime**. (Catch2 v3.7.1 is used only for `MusikaTests` and is not distributed in `Musika.exe`.)

If you find a vulnerability in an upstream dependency that demonstrably affects Musika, please report it to us using the channels above so we can assess exposure, coordinate upstream disclosure if needed, and update the pinned dependency.

## Verifying Official Releases

Only download Musika binaries from the official [GitHub Releases](https://github.com/T03TU/Musika/releases) page. Each Windows x64 release publishes five assets:

- `Musika-<version>-Windows-x64-Setup.exe`
- `Musika-<version>-Windows-x64-Setup.exe.sha256`
- `Musika-<version>-Windows-x64-payload.zip`
- `Musika-<version>-Windows-x64-payload.zip.sha256`
- `Musika-<version>-Windows-x64-manifest.json`

Before running an installer (official releases are currently unsigned—SignPath Foundation code signing is a future milestone pending community adoption), verify its SHA-256 checksum against the published `.sha256` file:

```powershell
Get-FileHash .\Musika-0.9.0-Windows-x64-Setup.exe -Algorithm SHA256
Get-Content .\Musika-0.9.0-Windows-x64-Setup.exe.sha256
```

You can also verify the embedded `MSKPAYL1` payload overlay and SHA-256 integrity with Python 3 (stdlib-only):

```powershell
python .\scripts\pack_installer.py --verify .\Musika-0.9.0-Windows-x64-Setup.exe
```

When automated SignPath code signing is adopted in a future milestone (see [docs/SIGNPATH_RELEASE.md](docs/SIGNPATH_RELEASE.md)), release binaries will also carry verifiable Authenticode signatures checked by [VerifySignPath.ps1](cmake/VerifySignPath.ps1).

## Security Design Summary

- **Offline desktop runtime:** `Musika.exe` operates offline with no analytics or telemetry, and builds with `JUCE_WEB_BROWSER=0` and `JUCE_USE_CURL=0` to minimize attack surface.
- **Hardened updater transport:** `MusikaSetup` / `MusikaMaintenance.exe` uses Windows WinHTTP configured for TLS 1.2/1.3, enforces HTTPS across manual redirects, and checks SHA-256 digests with Windows CNG (`BCrypt`).
- **Archive and path safety:** Payload extraction validates `MSKPAYL1` bounds (accounting for `IMAGE_DIRECTORY_ENTRY_SECURITY`), rejects traversal/drive/NTFS stream paths, and confines installs, repairs, and uninstalls within the target directory without removing user data by default. See [docs/INSTALLER_SPEC.md](docs/INSTALLER_SPEC.md).
- **Non-shell external launching:** External tools configured in **Settings → File** are spawned directly via `CreateProcessW` using `CommandLineToArgvW` quoting rules rather than through a shell.
- **No elevated installation required:** Per-user installation under `%LOCALAPPDATA%\Programs\Musika` avoids requiring administrator privileges.

## Safe Harbor

We welcome good-faith security research carried out in accordance with this policy. If you make a good-faith effort to avoid privacy violations, data destruction, and disruption to other users or GitHub infrastructure—and report findings privately under the terms above—we will treat your research as authorized and will not pursue legal action against you for investigating Musika.

Please limit your testing to your own local installations and test data.

---

For general bug reports and feature requests, see [CONTRIBUTING.md](CONTRIBUTING.md). For community conduct concerns, see [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Musika is licensed under [LICENSE](LICENSE) (`AGPL-3.0-or-later`).
