# File Settings, Autosave & Backups Specification

Musika's **Settings → File** panel (`FileSettingsPanel`) centralizes crash recovery and ring-buffer autosaves, portable user-data provisioning, Browser VFS search-folder management, external editor/tool CLI launching, plugin-scan access, and cache/preference resets.

## Panel Controls by Zone

| Zone | Control | Range / Options | Persistence |
| --- | --- | --- | --- |
| **Backup** | **Autosave** | `Never (just remind every 10 min)`, `Rarely (every 15 minutes)`, `Occasionally (every 10 minutes)` *(default)*, `Regularly (every 5 minutes)`, `Frequently (every 5 minutes & before risky operations)` | `workspace.xml` (`<fileSettings autosave="..."/>`) |
| **Backup** | **Location** | `Always save to the global folder`, `Save to the project data folder if there is one` *(default)* | `workspace.xml` (`location="..."`) |
| **Backup** | **Maximum** | `1–999` files (default `100`) | `workspace.xml` (`maxBackups="..."`) |
| **Backup** | **Open backup folder** | Opens the resolved backup directory in Explorer | — |
| **Plugins** | **Manage plugins...** | Opens the out-of-process VST3 scanner (`--scan-vst3`) options | `plugins.xml` |
| **User data folder** | **Browse...** / **Reset** | Default `Documents/Musika`; provisions `Audio/Recorded`, `Audio/Rendered`, `Projects/Backup`, `Projects/Templates`, `Presets`; warns on OneDrive/cloud paths | `workspace.xml` (`userDataFolder="..."`) |
| **Browser extra search folders** | 30-row table + buttons | **Add folder...**, **Remove** (also `Delete` key or right-click **Remove folder**), `Folder`, `Browser name` (falls back to leaf folder name when blank), `Type` (`Samples` / `Presets` / `Projects`) | `config.json` via `DirectoryManager` |
| **External tools** | 10-row table + options | `File`, `Name`, launch mode (`Launch with path`, `Launch with file`, `Launch at startup`), **Default editor** (single active slot) | `workspace.xml` (`<tool .../>`) |
| **Troubleshooting...** | **Reset browser cache** / **Reset settings** | Confirmation-guarded purge of `browser_state.json` + thumbnail/waveform LRU caches, or full reset of preferences to defaults | `browser_state.json`, `workspace.xml` |

## Architecture & Scheduling Flow

```mermaid
flowchart LR
    UI["FileSettingsPanel<br/>(Settings → File)"] -->|edits| FS["storage::FileSettings<br/>workspace.xml"]
    UI -->|30-slot table| DM["storage::DirectoryManager<br/>config.json"]
    FS --> Sched["storage::BackupScheduler<br/>injected clock, pure state"]
    Timer["MainContentComponent<br/>30 Hz timer + transport stop + risky ops"] --> Sched
    Sched -->|writeBackup| Store["storage::BackupStore<br/>atomic .tmp + FIFO prune"]
    Sched -->|remind| Status["Status bar reminder"]
    FS --> Layout["storage::UserDataLayout<br/>subtree + OneDrive check"]
    Layout --> Store
    FS --> Tools["storage::ExternalTools<br/>CreateProcessW detached"]
    Store --> Recovery["File → Revert to last backup<br/>& Browser → Current project → Backups"]
```

## Autosave Scheduler Matrix (`BackupScheduler`)

| Mode | Interval | Timer Expires (Stopped) | Timer Expires (Playing) | Transport Stop | Risky Operation (`loadProcessor` / scan) |
| --- | --- | --- | --- | --- | --- |
| `never` | 10 min | Status reminder only | Status reminder only | — | — |
| `rarely` | 15 min | `writeBackup` if dirty | Sets pending deferred flag | `writeBackup` if pending & dirty | — |
| `occasionally` *(default)* | 10 min | `writeBackup` if dirty | Sets pending deferred flag | `writeBackup` if pending & dirty | — |
| `regularly` | 5 min | `writeBackup` if dirty | Sets pending deferred flag | `writeBackup` if pending & dirty | — |
| `frequently` | 5 min | `writeBackup` if dirty | `writeBackup` if dirty (immediate) | — | `writeBackup` if dirty |

When the project has no edits since the last backup (`!dirtySinceBackup`), timed expirations skip writing and simply re-arm the next interval.

## Backup Naming, Atomic Writes & Pruning Safety (`BackupStore`)

- **Directory resolution (`resolveDirectory`)**:
  - When **Location** is `Save to the project data folder if there is one` and the current project is saved in an existing directory, backups are written to `<ProjectDir>/Backup/`.
  - Otherwise (untitled projects or `Always save to the global folder`), backups are written to `<UserDataFolder>/Projects/Backup/`.
- **Filenames (`fileName`)**:
  - Autosaves: `<ProjectName> (autosaved at HH-MM-SS).musika`
  - Manual **File → Save** overwrite snapshots (when Autosave ≠ `Never`): `<ProjectName> (overwritten at HH-MM-SS).musika`
  - Illegal filename characters are stripped via `juce::File::createLegalFileName`, defaulting to `Untitled`. Same-second collisions receive ` (2)`, ` (3)`, etc. before `.musika`.
- **Atomic writes & worker teardown**: Project JSON is serialized to memory on the message thread via `ProjectSerializer::serialiseToMemory()` (computing relative sample paths against the backup directory so parent-folder media resolves when a backup is opened), then written to `<target>.tmp` and atomically moved onto the target on a `std::jthread` worker joined on shutdown.
- **FIFO Pruning (`prune`)**: Retains the newest `maxBackups` (`1–999`) files per backup directory sorted by modification time (then filename). Pruning strictly matches regular, non-symlink files matching `^(.+) \((autosaved|overwritten) at (\d{2})-(\d{2})-(\d{2})\)(?: \((\d+)\))?\.musika$` and never deletes unrelated files, user projects, directories, or symlinks.

## `workspace.xml` `<fileSettings>` Schema

```xml
<fileSettings autosave="occasionally"
              location="projectFolderIfAvailable"
              maxBackups="100"
              userDataFolder="C:\MusikaData">
  <tool index="0"
        executable="C:\Program Files\Audacity\Audacity.exe"
        name="Audacity"
        mode="withFile"
        defaultAudioEditor="1"/>
</fileSettings>
```

Invalid or missing attributes fall back to safe defaults without throwing. Only the first non-empty tool with `defaultAudioEditor="1"` is retained during `FileSettings::sanitise()`.

## External Tools & Security (`ExternalTools`)

External executables are spawned detached with `CreateProcessW` on Windows (`DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP`, immediately closing process and thread handles to avoid handle leaks or zombies) and `juce::ChildProcess` on other platforms. Command-line arguments are quoted using Windows `CommandLineToArgvW` rules (`quoteWindowsArgument`) with no shell invocation (`cmd.exe`), preventing command injection from filenames containing spaces, quotes, backslashes, or `&`.

## Deliberate Scope Differences from FL Studio

- **No redundant clean-project snapshots**: Timed autosaves skip writing when the project is unchanged since the last backup.
- **Omitted unsupported subsystems**: FL Cloud cache, Optional Features (AI stem/mastering model downloads), and the Python Script editor are omitted because Musika does not include cloud asset downloads or embedded Python scripting.
- **Explicit cache & preference reset**: **Reset browser cache** purges `browser_state.json` and in-memory thumbnail/waveform LRU caches; **Reset settings** restores `File`, `Workspace`, and shortcut preferences after confirmation.
