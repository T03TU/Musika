# Automated SignPath Release Build

> **Status:** SignPath Foundation open-source code signing is currently **pending application approval**. Until SignPath secrets and variables are configured in GitHub Actions, pushing a `v*` tag automatically falls back to building, testing, and publishing an **unsigned** **Musika Studio Setup** installer alongside its `payload.zip`, `manifest.json`, and `.sha256` checksums (and **Actions → Build and Sign Windows Installer → Run workflow** with `sign_with_signpath: false` runs unsigned CI verification builds). Once SignPath is approved and configured, `v*` tag pushes will automatically run the full two-pass signing pipeline.

Musika’s [`.github/workflows/release-windows.yml`](../.github/workflows/release-windows.yml) workflow builds, tests, signs with [SignPath.io](https://signpath.io/), verifies, and publishes the Windows x64 **Musika Studio Setup** installer (`MusikaSetup`) and update/repair payload assets when a version tag (`v*`) is pushed or when run manually via **Actions → Build and Sign Windows Installer → Run workflow**. See [INSTALLER_SPEC.md](INSTALLER_SPEC.md) for the `MSKPAYL1` overlay and `manifest.json` specification.

## How the two-pass signing pipeline works

Because **Musika Studio Setup** bundles the payload-free `MusikaMaintenance.exe` inside `payload.zip` and appends `payload.zip` plus a 64-byte `MSKPAYL1` footer onto the unsigned `MusikaSetup.exe` PE stub, signing runs in two passes:

1. **Test and stage binaries:** Builds and runs `MusikaTests` (`Release`), then runs `MusikaInstallerStageUnsigned` to produce `out/installer/signpath/unsigned/Musika.exe` and `MusikaMaintenance.exe`.
2. **Pass 1 — Sign app and maintenance executables:** Submits `Musika.exe` and `MusikaMaintenance.exe` to SignPath (`musika-binaries`) and extracts the signed binaries to `out/installer/signpath/signed/`.
3. **Verify Pass-1 binaries & pack installer:** Runs `MusikaInstaller` with `-DMUSIKA_USE_SIGNPATH=ON -DMUSIKA_VERIFY_SIGNPATH=ON`, verifying Pass-1 signatures via [`VerifySignPath.ps1`](../cmake/VerifySignPath.ps1), generating optional demo projects from `tools/generate_*.py`, and invoking [`scripts/pack_installer.py`](../scripts/pack_installer.py) to produce:
   - Deterministic `out/installer/Musika-<version>-Windows-x64-payload.zip` (containing Pass-1-signed `Musika.exe` and `MusikaMaintenance.exe`, MSVC x64 runtime DLLs, `LICENSE.txt`, `NOTICE.md`, `Licenses/*`, optional `Demos/*.musika`, and `manifest.json`)
   - `out/installer/Musika-<version>-Windows-x64-payload.zip.sha256`
   - `out/installer/Musika-<version>-Windows-x64-manifest.json`
   - `out/installer/Musika-<version>-Windows-x64-Setup.exe` (unsigned `MusikaSetup.exe` stub + `payload.zip` + `MSKPAYL1` 64-byte footer + recomputed PE optional header `CheckSum`)
4. **Pass 2 — Sign and verify setup installer:** Submits `Musika-<version>-Windows-x64-Setup.exe` to SignPath (`musika-installer`), replaces the setup binary with the signed output (which appends the `WIN_CERTIFICATE` overlay after the `MSKPAYL1` footer), runs `MusikaInstallerVerifySignPath` (`VerifySignPath.ps1`) to confirm valid `SignPath Foundation` Authenticode signatures on all three executables, and runs `python scripts/pack_installer.py --verify` to confirm the `MSKPAYL1` footer and `payload.zip` SHA-256 survived Pass-2 signing intact via `IMAGE_DIRECTORY_ENTRY_SECURITY`.
5. **Publish all 5 assets:** Generates `Musika-<version>-Windows-x64-Setup.exe.sha256`, uploads workflow artifacts, and (on `v*` tag pushes) attaches all 5 release assets to the GitHub Release:
   1. `Musika-<version>-Windows-x64-Setup.exe`
   2. `Musika-<version>-Windows-x64-Setup.exe.sha256`
   3. `Musika-<version>-Windows-x64-payload.zip`
   4. `Musika-<version>-Windows-x64-payload.zip.sha256`
   5. `Musika-<version>-Windows-x64-manifest.json`

## 1. Configure SignPath.io

1. **Install the SignPath GitHub App** on the `T03TU/Musika` repository (required by `signpath/github-action-submit-signing-request@v3` for trusted build origin verification).
2. **Create a SignPath Project** (default slug expected by the workflow: `musika`, or override with `SIGNPATH_PROJECT_SLUG`).
3. **Create a Trusted Build System / CI user** in SignPath with submitter permissions on your signing policy, and generate its API token.
4. **Create two Artifact Configurations** in your SignPath project:
   - Slug `musika-binaries`: upload or paste [`packaging/signpath/binaries-artifact-configuration.xml`](../packaging/signpath/binaries-artifact-configuration.xml) (signs `Musika.exe` and `MusikaMaintenance.exe`)
   - Slug `musika-installer`: upload or paste [`packaging/signpath/installer-artifact-configuration.xml`](../packaging/signpath/installer-artifact-configuration.xml) (signs `Musika-*-Windows-x64-Setup.exe`)
5. **Create or note your Signing Policy** (default slug expected by the workflow: `release-signing`).

## 2. Configure GitHub Repository Secrets and Variables

In GitHub under **Settings → Secrets and variables → Actions**:

### Required Secret

| Name | Value |
| --- | --- |
| `SIGNPATH_API_TOKEN` | API token for the SignPath CI submitter user |

### Variables (or Secrets)

| Name | Required | Default | Description |
| --- | --- | --- | --- |
| `SIGNPATH_ORGANIZATION_ID` | Yes | — | SignPath Organization ID (GUID) — can be a repository Variable or Secret |
| `SIGNPATH_PROJECT_SLUG` | No | `musika` | SignPath project slug |
| `SIGNPATH_SIGNING_POLICY_SLUG` | No | `release-signing` | SignPath signing policy slug |
| `SIGNPATH_BINARIES_ARTIFACT_CONFIGURATION_SLUG` | No | `musika-binaries` | Artifact configuration slug for `Musika.exe` + `MusikaMaintenance.exe` |
| `SIGNPATH_INSTALLER_ARTIFACT_CONFIGURATION_SLUG` | No | `musika-installer` | Artifact configuration slug for `Musika-*-Windows-x64-Setup.exe` |
| `SIGNPATH_EXPECTED_SIGNER` | No | `SignPath Foundation` | Certificate subject substring checked by `VerifySignPath.ps1` |
| `SIGNPATH_TIMEOUT_SECONDS` | No | `1800` | Wait timeout in seconds for each SignPath signing request (increase if manual approval takes longer) |

## 3. Running a release or dry run

- **Dry-run without SignPath:** Go to **Actions → Build and Sign Windows Installer → Run workflow**, set `sign_with_signpath` to `false`, and run. This validates the Release build, `MusikaTests`, unsigned **Musika Studio Setup** packaging (`pack_installer.py`), and post-pack overlay verification in CI.
- **Release tag publishing (`v*`):** Update `project(Musika VERSION X.Y.Z LANGUAGES CXX)` in [`CMakeLists.txt`](../CMakeLists.txt), promote `## Unreleased` to `## X.Y.Z` in [`CHANGELOG.md`](../CHANGELOG.md), commit, and push tag `vX.Y.Z` (e.g., `v0.9.0`). If SignPath secrets are configured, the workflow signs `Musika.exe`, `MusikaMaintenance.exe`, and `Musika-<version>-Windows-x64-Setup.exe` (approve the two signing requests in SignPath if manual approval is enabled) and verifies both signatures and the `MSKPAYL1` payload overlay before publishing; if SignPath secrets are not yet configured, it logs a warning and publishes all 5 unsigned release assets alongside release notes extracted from `CHANGELOG.md`.

## 4. Clearing SmartScreen quickly on brand-new releases

Even with a valid SignPath Foundation Authenticode signature, a brand-new release hash can briefly trigger Edge/Windows SmartScreen until download reputation builds. Immediately after publishing a new signed release, submit the signed `Musika-<version>-Windows-x64-Setup.exe` to [Microsoft Security Intelligence File Submission](https://www.microsoft.com/en-us/wdsi/filesubmission) as a **software developer** so Microsoft pre-scans and clears the new release hash.
