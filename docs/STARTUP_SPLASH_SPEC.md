# Startup Loading Screen Specification

Musika's startup loading screen (`StartupSplashComponent` and `StartupSplashWindow` in `src/ui/StartupSplash.h/.cpp`) provides a native C++20 / JUCE desktop splash card displayed from the first moments of launch until the fullscreen workspace is ready.

## Design Goals & Prototype Assessment

The visual language and motion design are adapted from Musika's studio loading screen HTML prototype. Because `CMakeLists.txt` builds with `JUCE_WEB_BROWSER=0`, the splash screen is rendered natively with JUCE `Graphics` (no WebView, no HTML/JS runtime, and zero new external dependencies).

| HTML Prototype Element | Musika Native Implementation |
| --- | --- |
| Hardcoded palette (`#03090b`, `#00d4b8`, `#2ee87a`, `#b4ff2a`) | Replaced with `resolveSplashColours()` derived from the active `workspace::Palette` and `ThemeOverrides` (all 9 presets, including light-mode **Daylight Studio**). |
| Centered `560 × 360 px` splash card + vignette + top accent hairline | Preserved as a borderless, transparent-margin (`22 px` multi-layer drop shadow) desktop window (`StartupSplashWindow`), with corner radius derived from `theme.cornerRadius()` clamped to `6–22 px`. |
| Ambient 3-layer tapered harmonic sine waves | Rendered natively at `60 Hz` with `juce::Path` and `sin(π·x/w)` edge tapering, tinted by `audio`, `accent`, and `signal` (softened alpha on light themes). |
| Centerpiece `112 × 112 px` icon, breathing halo, rotating ring shimmer, tracked `MUSIKA` wordmark | Uses `MusikaBranding::musika_png` recolored to match the active theme (`recolourSplashIcon()`), overlaid with a rotating shimmer arc and breathing halo. Falls back cleanly to a native vector "M" waveform when no brand image is supplied (e.g., `MusikaTests`). |
| Top meta bar (`v1.0.0-alpha • 64-bit DSP`, `BOOT`/`READY` LED) | Dynamically pulls `MUSIKA_VERSION` from CMake and displays `32-bit float DSP` to match Musika's real `AudioEngine` pipeline. |
| Fake timed sleep loop & dev preview toolbar | Removed. Progress reflects actual startup milestones with smooth ease-out cubic interpolation. |
| Inaccurate labels (`CLAP`, `CoreAudio`, `APDC`) | Replaced with truthful Windows / Musika subsystem labels (`VST3`, `audio engine`, `sample library & browser`, `Channel Rack, Piano Roll & Mixer`, `audio routing & MIDI devices`). |
| Exit transition | Brief `~220 ms` `READY` hold followed by a `280 ms` opacity fade and subtle scale-down (`1.0 → 0.96`) directly over the revealed fullscreen `MainWindow`. |

## Startup Architecture & Single Audio Initialization

Before creating `StartupSplashWindow`, `MusikaApplication::initialise()` calls `loadStartupConfig(defaultWorkspaceXmlFile())` to read `%APPDATA%\Musika\workspace.xml` once:

- Extracts `themePreset`, `themeOverrides` (with legacy top-level `accent` fallback), and any saved `<audio><DEVICESETUP>` XML element.
- Passes `savedDeviceSetupXml` directly into `AudioEngine::initialise(...)` in Stage 1 and skips duplicate device initialization inside `MainContentComponent::loadWorkspaceSettings(true)`.

```mermaid
flowchart TD
    Start["MusikaApplication::initialise()"] --> CLI{"--scan-vst3 or<br/>--register-file-types?"}
    CLI -- Yes --> Headless["Run utility & quit()<br/>(no splash window)"]
    CLI -- No --> PreCfg["loadStartupConfig(workspace.xml)<br/>Theme, overrides & DEVICESETUP"]
    PreCfg --> Splash["Show StartupSplashWindow<br/>Frame 1 matches user theme (0%, BOOT)"]
    Splash --> S1["14% — AudioEngine::initialise(savedDeviceXml)"]
    S1 --> S2["30% — Construct MainWindow shell & load preferences"]
    S2 --> S3["46% — PluginManager::loadKnownPlugins()"]
    S3 --> S4["66% — DirectoryManager::rescanAll()<br/>(cancellable std::jthread)"]
    S4 --> S5["84% — Browser state, Workspace UI & default project"]
    S5 --> S6["96% — Mixer inputs, focus listener, startup tools & 30 Hz timer"]
    S6 --> S7["99% — Open CLI .musika arg (if provided)"]
    S7 --> Ready["100% — READY (~220 ms settle)"]
    Ready --> Reveal["MainWindow::revealFromSplash() (fullscreen)<br/>Fade/scale out splash (~280 ms) & destroy"]
```

## Startup Milestones (`SplashStage`)

| Stage | Target `%` | Displayed Label | Work Executed |
| --- | --- | --- | --- |
| `boot` | `0%` | `Initializing 32-bit float audio engine...` | Initial splash frame painted immediately. |
| `audioEngine` | `14%` | `Initializing 32-bit float audio engine...` | `AudioEngine::initialise(savedDeviceSetupXml)`. |
| `workspaceSettings` | `30%` | `Loading workspace theme & preferences...` | Construct `MainWindow` / `MainContentComponent` (deferring heavy stages and skipping duplicate audio open). |
| `pluginCatalog` | `46%` | `Loading VST3 plugin catalog...` | `MainContentComponent::runStartupPluginCatalog()`. |
| `sampleLibrary` | `66%` | `Indexing sample library & browser...` | `DirectoryManager::loadConfig()` + `rescanAll()` on cancellable `std::jthread`. |
| `workspaceUi` | `84%` | `Preparing Channel Rack, Piano Roll & Mixer...` | `browser.loadBrowserState()`, `syncBrowser()`, `setupWorkspace()`, `replaceProject({})`. |
| `routingAndMidi` | `96%` | `Configuring audio routing & MIDI devices...` | Attach device/focus listeners, configure mixer inputs/rate, launch startup external tools, start `30 Hz` timer. |
| `openingProject` | `99%` | `Opening project file...` | Shown only when a `.musika` file argument is supplied on launch (or arrives via `anotherInstanceStarted` during boot). |
| `ready` | `100%` | `Workspace ready.` | Switches LED to steady `READY`, holds `~220 ms`, reveals fullscreen `MainWindow`, fades out splash over `~280 ms`. |

## Theme Matching Contract (`SplashColours`)

`resolveSplashColours(const workspace::Palette&, float cornerRadius)` ensures every user theme looks intentional from frame 1:

- **Dark themes (`presets 0–7`)**: Radial gradient card from a subtly tinted `panel` centre to a darkened `background` edge, bright `audio → accent → signal` triad progress bar and sine waves, `line`/`accent` hairline border, and luminous specular top edge.
- **Light theme (`Daylight Studio`, `preset 8`, or any custom light `background` override)**: Crisp frosted porcelain card surface (`raised`/`panel`), darker readable accent adjustments (`ensureReadableAccent()`), gentler sine-wave alpha (`0.06–0.11`), and high-contrast dark typography.
- **Corner Radius**: `cardRadius = clamp(10.0 + cornerRadius, 6.0, 22.0)` (gives `16 px` at the default `6 px` workspace corner radius).
- **Theme-Recolored Brand Icon**: `recolourSplashIcon()` maps `assets/musika.png` luminance along a diagonal `accentStart → accentMid → accentEnd` ramp adapted to light or dark backgrounds.
- **Resilience**: Missing, empty, or malformed `workspace.xml` falls back safely to default `Slate` (`preset 0`). Out-of-range theme indices, contrast values, corner radii, and NaN/infinite progress values are clamped safely.

## Headless CLI Bypass & Shutdown Safety

- **CLI Utilities**: `--scan-vst3` and `--register-file-types` exit early in `MusikaApplication::initialise()` before creating `StartupSplashWindow`, keeping background plugin scans and file-association updates invisible and fast.
- **Zero-Zombie Shutdown**:
  - `MusikaApplication` guards every async `MessageManager::callAsync` and `Timer::callAfterDelay` continuation with a shared `std::atomic<bool> startupAlive` flag cleared in `shutdown()`.
  - `MainContentComponent::cancelStartupWorkers()` requests stop and joins `startupScanWorker` (`std::jthread`) before tearing down UI/storage state.
  - `MainContentComponent::~MainContentComponent()` only removes `deviceManager` and `Desktop` focus listeners if `startupRoutingReady` was reached, making mid-boot quit completely safe.
  - `StartupSplashWindow::~StartupSplashWindow()` stops all timers and removes itself from the desktop cleanly.

## Related Documentation

- [Workspace UI, Themes & Top Ribbon Specification](WORKSPACE_UI_SPEC.md)
- [User Guide](USER_GUIDE.md)
- [Windows Smoke-Test Checklist](SMOKE_TEST_CHECKLIST.md)
