# Workspace UI, Themes & Top Ribbon Specification

Musika's workspace chrome (`WorkspaceTheme`, `MainWindow`, `TopRibbonComponent`, `AudioMonitorComponent`, and `WorkspaceSettingsPanel`) provides a custom theme-synced title bar, a modular two-row draggable ribbon, a lock-free global audio monitor, 9 built-in colour themes with per-surface overrides, and persistent `workspace.xml` customization.

## Custom Musika Title Bar

`MainWindow` disables the OS window frame (`setUsingNativeTitleBar(false)`) and renders a custom `32 px` (`WorkspaceTheme::customTitleBarHeight`) title bar through `WorkspaceTheme`:

- **Chrome & Accent Sync**: `WorkspaceTheme::drawDocumentWindowTitleBar()` fills a vertical gradient from `panel` (top) to `background` (bottom), draws a `2 px` top `accent` strip and a `1 px` bottom `line` divider, and renders the application icon (up to `18 × 18 px`), a `5 px` `accent` indicator dot, and the project/window title in bold `13 pt` `Segoe UI`.
- **Theme-Aware Header Logo**: `MainContentComponent::updateHeaderLogo()` recolors the `128 × 128 px` brand icon from the active theme palette (`panel`, `raised`/`canvas`, `accent`, and `text`), adapting contrast for light (`background.getPerceivedBrightness() > 0.5f`) versus dark themes.
- **Title-Bar Ribbon Mode Button**: `TitleBarRibbonButton` (`28 px` wide, placed immediately left of the window buttons in `MainWindow::resized()`) opens `MainContentComponent::showRibbonModeMenu()` to switch **Ribbon Display Mode**, **Icon & UI Density**, or open **Settings → Workspace**.
- **Custom Vector Window Buttons**: `MusikaWindowButton` (`36 px` wide × title bar height) draws vector **Minimise**, **Maximise/Restore**, and **Close** glyphs with `1.4 px` strokes. **Close** highlights in `#E04355` (hover) and `#C9303E` (pressed) with a white cross; **Minimise** and **Maximise** highlight using `raised` and `text`/`muted` palette colours.
- **Secondary Windows**: All native plugin and effect windows (`ChannelSamplerWindow`, `AutomationClipWindow`, `EffectWindow`, `HexionWindow`, `OctaformWindow`, `KinetikWindow`) and hosted VST3 editors (`ExternalPluginWindow`) use `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`, `WorkspaceTheme::pluginTitleBarHeight = 30`). Non-plugin utility windows (`TempoTapperWindow`, `ChannelCustomizeDialog`, `Settings`, and `About`) retain their existing title bars for now.

## Plugin Subwindows, Custom Title Bars & Live Theming

`PluginWindowHost` and `PluginWindowFrame` (`src/ui/PluginWindowFrame.h/.cpp`) unify window chrome, workspace hosting, and live theme updates across every native generator/effect editor and hosted VST3 plugin without touching audio DSP or real-time thread performance:

- **Custom `30 px` Plugin Title Bar (`PluginWindowFrame`)**:
  - Disables the OS window frame (`setUsingNativeTitleBar(false)`) and renders through `WorkspaceTheme::drawDocumentWindowTitleBar()` at `WorkspaceTheme::pluginTitleBarHeight = 30` (preserving `customTitleBarHeight = 32` on `MainWindow`), inheriting the theme-synced `2 px` top `accent` hairline and `1 px` bottom `line` divider.
  - Adds a vector **Detach / Attach** toggle button (`↗` / `↙`, `DetachButton`, `30 px` wide left of the window buttons) with tooltips (*"Detach plugin into separate window"* / *"Attach plugin inside Musika window"*). Double-clicking the title bar outside its buttons also toggles attach/detach state.
  - Draws a `1 px` focus frame in `paintOverChildren()` (`accent.withAlpha(0.55f)` when active, `line` when inactive).
  - `AutomationClipEditor` sub-dialogs (`MappingFormulaWindow` and `OptionPromptWindow`) likewise use custom non-OS `30 px` title bars synced to the active `WorkspaceTheme`.
- **Unified Attach/Detach Hosting (`PluginWindowHost`)**:
  - Attached plugin subwindows float as borderless Win32 owned windows (`GWLP_HWNDPARENT` set to `MainWindow`'s `HWND` with `WS_EX_APPWINDOW` cleared so they stay above Musika without adding taskbar buttons or suffering VST3 airspace punch-through).
  - Bounds stay clamped to `pluginWorkspaceScreenBounds()` (excluding the docked `AlwaysVisible` ribbon or `AutoHide` strip and the footer) so attached title bars remain reachable. Resizing, moving, toggling fullscreen, or changing ribbon layout on `MainWindow` shifts and re-clamps attached windows automatically (`PluginWindowHost::reclampAttachedWindows()` called from `MainContentComponent::resized()`).
  - Initial placement cascades across 8 slots (`28 × 28 px` step) inside the workspace (`nextCascadePosition()`).
  - Detaching clears `GWLP_HWNDPARENT` and restores `WS_EX_APPWINDOW` so the window can move onto any monitor with independent saved bounds (`lastAttachedBounds` / `lastDetachedBounds`). Toggling attach/detach performs **zero editor or processor teardown**—playback continues uninterrupted.
  - `ExternalPluginWindow` hosts VST3 `AudioPluginInstance` editors (with `GenericAudioProcessorEditor` fallback) inside `PluginWindowFrame`, syncing and re-clamping when the plugin resizes its own editor (`childBoundsChanged()`). The acyclic `musika::plugins::PluginWindow` helper also defaults to `useNativeTitleBar = false`.
- **Live Theme Propagation (`workspace::PluginColours`)**:
  - `workspace::resolvePluginColours(const Palette&)` derives a semantic colour set (`isLight`, `bg`, `surface`, `canvas`, `elevated`, `elevatedHover`, `border`, `borderStrong`, `ink`, `textSec`, `textMuted`, `accent`, `accentSoft`, `accentBorder`, `onAccent`, `audio`, `audioSoft`, `audioBorder`, `signal`, `signalSoft`, `warn`, `warnSoft`, `warnBorder`, `crit`, `critSoft`, `critBorder`, `lcdBg`, `lcdText`) from the active preset and `ThemeOverrides`, adapting contrast automatically for dark presets and light-mode **Daylight Studio** (`preset 8`).
  - Changing themes or overrides in **Settings → Workspace** calls `pluginWindowHost.applyTheme(theme)` inside `applyWorkspaceTheme()`, updating every registered frame and invoking `onThemeChanged()` → `editor->applyTheme(theme)` live with zero DSP or runtime performance impact.

```mermaid
flowchart LR
    Theme["WorkspaceTheme (9 Presets + ThemeOverrides)"] --> Resolve["workspace::resolvePluginColours()"]
    Theme --> Apply["applyWorkspaceTheme()"]
    Apply --> Host["PluginWindowHost"]
    Host -->|"register / shift / clamp / applyTheme"| Frame["PluginWindowFrame (30 px Custom Bar + Detach/Attach)"]
    Frame --> Native["Native Editors (Hexion / OCTAFORM / KINETIK / Sampler / Automation / FX)"]
    Frame --> Ext["ExternalPluginWindow (VST3 Editor / Generic)"]
    Resolve --> Native
```

## Modular Draggable Ribbon (`TopRibbonComponent`)

The top ribbon organizes transport, pattern, input, project, monitor, editor, and workspace controls into 10 independent `SectionFrame` cards across two rows (`Row 0` base height `56 px`, `Row 1` base height `43 px`, plus `14 px` per row when `showSectionHeaders` is enabled).

### Ribbon Sections (`RibbonSectionId`)

| ID (`key`) | Default Name | Default Row | Default Order | Width (`min / pref`, flex) | Controls |
| --- | --- | --- | --- | --- | --- |
| `project` | `Project` | `0` (Top) | `0` | `120 / 165`, flexible | **File** menu, project title |
| `pattern` | `Pattern` | `0` (Top) | `1` | `290 / 396`, fixed | **Pattern** picker, **New**, **Duplicate**, **Rename**, **Bars** |
| `transport` | `Transport` | `0` (Top) | `2` | `298 / 330`, fixed | Left-to-right: **Play**, **Stop**, **Loop** (`loopButton`), **Record audio**, **Pattern/Song** mode, **Auto-scroll** (`autoScrollButton`); far right: **Output volume** knob |
| `metronome` | `Metronome` | `0` (Top) | `3` | `76 / 86`, fixed | **Metronome**, **Precount** |
| `tempo` | `Tempo` | `0` (Top) | `4` | `186 / 206`, fixed | **BPM**, **Tap tempo**, **Position** readout |
| `input` | `Input` | `1` (Bottom) | `0` | `112 / 122`, fixed | **Typing piano**, **Piano input**, **Record notes** |
| `settings` | `Settings` | `1` (Bottom) | `1` | `76 / 86`, fixed | **Audio**, **Settings** |
| `editors` | `Editors` | `1` (Bottom) | `2` | `310 / 396`, flexible | **Playlist**, **Channel Rack**, **Piano Roll**, **Mixer** |
| `monitor` | `Monitor` | `1` (Bottom) | `3` | `148 / 210`, flexible | `AudioMonitorComponent` (waveform & stereo meters) |
| `workspace` | `Workspace` | `1` (Bottom) | `4` | `280 / 356`, flexible | **Workspace** menu, **Channel** toggle, **Library** toggle, **Maximise** |

### Layout, Drag-and-Drop & Context Menu

- **Uniform Section Cards**: Each `SectionFrame` draws a rounded `panel` card (`min(6 px, cornerRadius)`) with a `line` border, an uppercase `9.5 pt` header bar with a horizontal divider, and a `3 × 2` dot drag grip indicator on hover.
- **Drag-and-Drop Reordering**: Left-dragging any section frame by at least `6 px` initiates a `DragAndDropContainer` drag (`musika.ribbon.section:<key>`). `TopRibbonComponent` computes the nearest insertion slot within or across Row 0 and Row 1 and paints a `3 px` `accent` vertical drop indicator over children. Dropping updates `RibbonPreferences`, recalculates ribbon height if a row becomes empty or occupied, and saves `workspace.xml`.
- **Right-Click Context Menu**: Right-clicking any section frame offers:
  - **Rename section...** — opens a modal prompt to set a custom label (leave blank to restore the default name).
  - **Hide section** — hides the section from the ribbon (re-enable in **Settings → Workspace**).
  - **Move to Top Row** / **Move to Bottom Row** — moves the section to the end of the opposite row.
  - **Show Section Headers** — toggles the `14 px` uppercase section title bars globally.
  - **Reset Ribbon Layout** — restores all 10 sections to default rows, order, visibility, and names.

### Display Modes (`RibbonDisplayMode`) & Density (`RibbonDensity`)

- **Display Modes**:
  - `AlwaysVisible` (`alwaysVisible`, default): Docked full-width at the top of the workspace, reserving `preferredHeight()`.
  - `AutoHide` (`autoHide`): Reserves a `10 px` (`autoHideStripHeight`) top strip with a centered pill indicator when collapsed; expands as an overlay (`10 px` horizontal inset, `4 px` top offset) when the cursor enters the top hot zone or interacts with the ribbon, and collapses after 8 timer ticks away (`updateAutoHideRibbonState()`).
  - `Floating` (`floating`): Renders as a floating rounded card (`10 px` horizontal inset, `6 px` top offset) with drop shadow and `accent` border over the workspace without reserving vertical space.
  - `Hidden` (`hidden`): Hides the ribbon (`preferredHeight() == 0`); re-enable via `TitleBarRibbonButton` or **Settings → Workspace**.
- **Icon & UI Density**: `RibbonDensity` scales row heights (`row0Height` / `row1Height`), section header height (clamped `0.85×–1.15×`), section metrics, and `WorkspaceIconButton::setIconScale()` (clamped `0.65×–1.50×`):
  - `Compact` (`compact`): `0.82×`
  - `Default` (`default`): `1.00×`
  - `Comfortable` (`comfortable`): `1.22×`

## Global Audio Monitor (`AudioMonitorComponent` & `MonitorRingBuffer`)

```mermaid
flowchart LR
    Audio["AudioEngine::audioDeviceIOCallbackWithContext<br/>(Audio Thread)"] -->|wait-free push| Ring["engine::MonitorRingBuffer<br/>8192-sample atomic L/R ring"]
    Timer["MainContentComponent<br/>30 Hz UI Timer"] -->|lock-free copyMonitorSnapshot| Ring
    Ring -->|mono waveform + L/R peak & RMS| Mon["AudioMonitorComponent<br/>Combined / Oscilloscope / StereoMeter"]
```

- **Lock-Free Ring Buffer (`engine::MonitorRingBuffer`)**:
  - Fixed `8192`-sample capacity (~`170 ms` at `48 kHz`), power-of-two masked, using `std::array<std::atomic<float>, 8192>` for left/right channels and `std::atomic<std::uint64_t> writePos` (`is_always_lock_free`).
  - The audio thread writes non-blocking sanitized samples (`0.0f` for non-finite values). The UI thread reads a consistent snapshot (`512` waveform samples averaged to mono `0.5 * (L + R)`, plus stereo `peak` and `RMS` over the window, or `1024` samples when only meters are requested).
- **Display Modes & Ballistics**:
  - `Combined` *(default)*: Left `65%` rising-zero-crossing oscilloscope waveform (`palette.audio`) + right `35%` vertical stereo L/R meters with clip LEDs.
  - `Oscilloscope`: Full-width rising-zero-crossing waveform.
  - `StereoMeter`: Full-width horizontal L/R meters with clip LEDs and `-48`, `-24`, `-12`, `-6`, `0` dBFS scale ticks.
  - Meter ballistics run over `-48..0 dBFS` with `peakDecay = 0.88`, `rmsDecay = 0.82`, `holdDecay = 0.94`, `peakHoldFrames = 36`, and `clipThreshold = 0.99` (`#FF4D5A` clip indicator).
- **Interactions**: Left-click cycles `Combined → Oscilloscope → Stereo Meter → Combined`. Right-click opens a menu to select any mode directly or **Clear Clip Indicator**. The selected mode persists in `workspace.xml`.

## Theme Presets & Overrides (`WorkspaceTheme`)

Musika ships **9 built-in colour presets** (`workspace::presetCount = 9`):

| Index | Preset Name | Style | Accent Hex | Background Hex |
| --- | --- | --- | --- | --- |
| `0` | **Slate** *(default)* | Cool dark slate | `#71E1C0` | `#101419` |
| `1` | **Midnight** | Deep violet-indigo | `#CAB0FF` | `#15121E` |
| `2` | **Warm Studio** | Warm espresso-amber | `#F3BA73` | `#181512` |
| `3` | **FL Carbon** | Neutral charcoal & orange | `#FF8C2E` | `#1B1E23` |
| `4` | **Obsidian** | High-contrast indigo | `#818CF8` | `#0E1015` |
| `5` | **Nordic Frost** | Steel blue | `#7CC4FF` | `#161E26` |
| `6` | **Emerald Lab** | Forest green | `#3FE08C` | `#0D1512` |
| `7` | **Crimson Dark** | Burgundy & rose | `#FF5C77` | `#161013` |
| `8` | **Daylight Studio** | Light theme | `#2563EB` | `#E6EAF0` |

### `ThemeOverrides` & **Settings → Workspace** Controls

`WorkspaceSettingsPanel` (**Settings → Workspace**) exposes live-previewed controls that apply across the main window, title bar, ribbon, audio monitor, and tool windows:

- **Theme**: Preset selector (`0–8`). When `background.getPerceivedBrightness() > 0.5`, JUCE switches from `getDarkColourScheme()` to `getLightColourScheme()`.
- **Colour Overrides**: Interactive swatch picker, hex input (`#RRGGBB` / `#AARRGGBB` / `0x...`), and per-row **Reset** for **Accent**, **Background**, **Panel**, and **Audio / Visualizer** (`ThemeOverrides` also supports `canvas`, `raised`, `line`, `text`, `muted`, and `signal` in XML).
- **Surface Contrast**: `0.50` to `1.50` (default `1.00`, step `0.05`). Values above `1.0` push background/canvas toward black (or white in light themes) and foreground/lines toward higher contrast; values below `1.0` soften panel, canvas, raised, line, muted, and text surfaces toward `background`.
- **Corner Roundness**: `0` to `14 px` (default `6 px`, step `1 px`), controlling button, card, and monitor corner radii.
- **Reset All Theme Overrides**: Restores all colour overrides, contrast (`1.0`), and corner roundness (`6 px`).
- **Ribbon & UI Sections**: Choose **Ribbon display** (`Ribbon always visible`, `Auto-hide ribbon`, `Hide ribbon`, `Floating ribbon`) and **Icon density** (`Compact`, `Default`, `Comfortable`), toggle **Show section titles**, pick **Audio monitor mode**, toggle section visibility, edit custom section titles, move sections between **Top** / **Bottom** rows, reorder with **Up** / **Down**, or click **Reset Ribbon Defaults**.

## `workspace.xml` Schema & Backwards Compatibility

Workspace appearance and ribbon layout persist in `workspace.xml` alongside `libraryConfig()`:

```xml
<workspace theme="0" accent="#71e1c0" loopEnabled="1" autoScrollMode="1" ...>
  <themeOverrides contrast="1.0" cornerRadius="6.0" accent="#71e1c0"
                  background="#101419" panel="#191f27" audio="#8ebdf7"/>
  <ribbon showSectionHeaders="1" monitorMode="combined" displayMode="alwaysVisible" density="default">
    <Section id="project" row="0" order="0" visible="1"/>
    <Section id="pattern" row="0" order="1" visible="1"/>
    <Section id="transport" row="0" order="2" visible="1"/>
    <Section id="metronome" row="0" order="3" visible="1"/>
    <Section id="tempo" row="0" order="4" visible="1"/>
    <Section id="input" row="1" order="0" visible="1"/>
    <Section id="monitor" row="1" order="3" visible="1"/>
    <Section id="settings" row="1" order="1" visible="1"/>
    <Section id="editors" row="1" order="2" visible="1"/>
    <Section id="workspace" row="1" order="4" visible="1"/>
  </ribbon>
</workspace>
```

- **Loop & Auto-Scroll Preferences**: `loopEnabled` (`0`/`1`, default `1`) stores the Transport **Loop** toggle state; `autoScrollMode` (`0` = Off, `1` = Page turn, `2` = Continuous, default `1`) stores the Timeline Autoscroller mode. Ruler loop ranges themselves are session-only and are not persisted in `workspace.xml` or `.musika` project files. See [Universal Looper & Timeline Autoscroller specification](LOOPER_AUTOSCROLL_SPEC.md).
- **Legacy Accent Fallback**: `saveWorkspaceSettings()` continues to write the top-level `accent` attribute when an accent override is active, and `ThemeOverrides::fromXml()` falls back to that legacy `accent` attribute if no `<themeOverrides>` child or `accent` override is present.
- **Sanitisation**: Out-of-range `theme`, `contrast` (`0.5..1.5`), `cornerRadius` (`0..14`), invalid hex strings, or duplicate/out-of-range ribbon `row`/`order` values are clamped and normalised without throwing.

## Startup Loading Screen

Before constructing the main window, `MusikaApplication::initialise()` pre-reads `theme`, `themeOverrides`, legacy `accent`, and `<audio><DEVICESETUP>` from `workspace.xml` via `loadStartupConfig()` so the native `560 × 360 px` **Startup Splash Card** (`StartupSplashWindow` in `src/ui/StartupSplash.h/.cpp`) matches the user's configured theme from frame 1—including all 9 presets, light-mode **Daylight Studio**, contrast, and corner radius—and eliminates duplicate audio device initialization on boot. See [Startup Loading Screen specification](STARTUP_SPLASH_SPEC.md).
