# Automated SignPath Release Build

> **Status:** SignPath Foundation open-source code signing is currently **pending application approval**. Until SignPath secrets and variables are configured in GitHub Actions, pushing a `v*` tag automatically falls back to building, testing, and publishing an **unsigned** Windows installer with its `.sha256` checksum and generated release notes (and **Actions → Build and Sign Windows Installer → Run workflow** with `sign_with_signpath: false` runs unsigned CI verification builds). Once SignPath is approved and configured, `v*` tag pushes will automatically run the full two-step signing pipeline.

Musika’s [`.github/workflows/release-windows.yml`](../.github/workflows/release-windows.yml) workflow is configured to build, test, sign with [SignPath.io](https://signpath.io/), verify, and publish the Windows x64 installer when a version tag (`v*`) is pushed or when run manually via **Actions → Build and Sign Windows Installer → Run workflow**.

## How the two-step signing pipeline works

NSIS embeds `Uninstall.exe` inside `Musika-<version>-Windows-x64-Setup.exe`, so signing happens in two passes:

1. **Test and stage binaries:** Builds and runs `MusikaTests` (`Release`), then runs `MusikaInstallerStageUnsigned` to produce `out/installer/signpath/unsigned/Musika.exe` and `Uninstall.exe`.
2. **Sign app and uninstaller:** Submits `Musika.exe` and `Uninstall.exe` to SignPath and extracts the signed binaries to `out/installer/signpath/signed/`.
3. **Package installer:** Runs `MusikaInstaller` with `-DMUSIKA_USE_SIGNPATH=ON -DMUSIKA_VERIFY_SIGNPATH=ON`, which verifies the signed `Musika.exe` and `Uninstall.exe` via [`VerifySignPath.ps1`](../cmake/VerifySignPath.ps1) and compiles `out/installer/Musika-<version>-Windows-x64-Setup.exe`.
4. **Sign and verify installer:** Submits `Musika-<version>-Windows-x64-Setup.exe` to SignPath, replaces the setup binary with the signed output, and runs `MusikaInstallerVerifySignPath` to confirm valid `SignPath Foundation` Authenticode signatures on all three executables.
5. **Publish:** Generates `Musika-<version>-Windows-x64-Setup.exe.sha256`, uploads workflow artifacts, and (on `v*` tag pushes) attaches both files to the GitHub Release.

## 1. Configure SignPath.io

1. **Install the SignPath GitHub App** on the `T03TU/Musika` repository (required by `signpath/github-action-submit-signing-request@v3` for trusted build origin verification).
2. **Create a SignPath Project** (default slug expected by the workflow: `musika`, or override with `SIGNPATH_PROJECT_SLUG`).
3. **Create a Trusted Build System / CI user** in SignPath with submitter permissions on your signing policy, and generate its API token.
4. **Create two Artifact Configurations** in your SignPath project:
   - Slug `musika-binaries`: upload or paste [`packaging/signpath/binaries-artifact-configuration.xml`](../packaging/signpath/binaries-artifact-configuration.xml)
   - Slug `musika-installer`: upload or paste [`packaging/signpath/installer-artifact-configuration.xml`](../packaging/signpath/installer-artifact-configuration.xml)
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
| `SIGNPATH_BINARIES_ARTIFACT_CONFIGURATION_SLUG` | No | `musika-binaries` | Artifact configuration slug for `Musika.exe` + `Uninstall.exe` |
| `SIGNPATH_INSTALLER_ARTIFACT_CONFIGURATION_SLUG` | No | `musika-installer` | Artifact configuration slug for `Musika-*-Windows-x64-Setup.exe` |
| `SIGNPATH_EXPECTED_SIGNER` | No | `SignPath Foundation` | Certificate subject substring checked by `VerifySignPath.ps1` |
| `SIGNPATH_TIMEOUT_SECONDS` | No | `1800` | Wait timeout in seconds for each SignPath signing request (increase if manual approval takes longer) |

## 3. Running a release or dry run

- **Dry-run without SignPath:** Go to **Actions → Build and Sign Windows Installer → Run workflow**, set `sign_with_signpath` to `false`, and run. This validates the Release build, `MusikaTests`, and unsigned NSIS packaging in CI.
- **Release tag publishing (`v*`):** Update `project(Musika VERSION X.Y.Z LANGUAGES CXX)` in [`CMakeLists.txt`](../CMakeLists.txt), update [`CHANGELOG.md`](../CHANGELOG.md), commit, and push tag `vX.Y.Z` (e.g., `v0.6.0`). If SignPath secrets are configured, the workflow signs `Musika.exe`, `Uninstall.exe`, and `Musika-<version>-Windows-x64-Setup.exe` (approve the two signing requests in SignPath if manual approval is enabled) before publishing; if SignPath secrets are not yet configured, it logs a warning and publishes the unsigned installer, `.sha256` checksum, and release notes extracted from `CHANGELOG.md`.

## 4. Clearing SmartScreen quickly on brand-new releases

Even with a valid SignPath Foundation Authenticode signature, a brand-new release hash can briefly trigger Edge/Windows SmartScreen until download reputation builds. Immediately after publishing a new signed release, submit the signed `Musika-<version>-Windows-x64-Setup.exe` to [Microsoft Security Intelligence File Submission](https://www.microsoft.com/en-us/wdsi/filesubmission) as a **software developer** so Microsoft pre-scans and clears the new release hash.
