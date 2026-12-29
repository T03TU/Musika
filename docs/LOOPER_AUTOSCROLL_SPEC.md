# Universal Looper & Timeline Autoscroller Specification

Musika's **Universal Looper** and **Timeline Autoscroller** provide seamless, sample-accurate looping across both **Pattern** and **Song** modes, interactive ruler loop-range selection in the Playlist, and non-intrusive playhead following across timeline editors—with zero real-time allocations, zero locks on the audio thread, and zero project schema bump (remains **v14**).

## Design Summary

- **Full-length looping by default**: **Pattern mode** (`[0, patternEnd)`) and **Song mode** (`[songStartBeat, songEnd)`, starting at `0` when the start marker is at the beginning) loop continuously when the Transport **Loop** toggle is enabled (`loopEnabled = true` by default, persisted in `workspace.xml`).
- **Session-only ruler loop range**: `Ctrl + Left-drag` on the Playlist ruler (`timeSelection`) defines an explicit `[loopStart, loopEnd)` loop region for the current session. It is cleared automatically on **New** / **Open** project so it never alters the `.musika` project schema (`v14`).
- **Safety-first guards**: Offline WAV export (`setRenderMode(true)`) never loops; Song-mode audio recording suppresses auto-looping; Pattern-mode MIDI overdub recording preserves continuity by accumulating `recordingLoopOffset += (loopEnd - loopStart)`.
- **Three-mode Timeline Autoscroller**: Follows the playhead in **Off** (`0`), **Page turn** (`1`, default), or **Continuous** (`2`, `35%` viewport anchor) mode across the **Playlist** (Song mode), **Piano Roll** (Pattern mode), and multi-bar **Channel Rack** (Pattern mode), always yielding while the user drags or edits.

## Architecture & Real-Time Data Flow

```mermaid
flowchart LR
    Ruler["Playlist Ruler (Ctrl+Left-Drag)"] -->|"onTimeSelectionChanged"| Sync["MainContentComponent::syncSequencerLoopRange()"]
    Toggle["Transport Loop Toggle (workspace.xml: loopEnabled)"] -->|"setLoopEnabled()"| Seq["Sequencer Atomics + Seqlock (loopRangeSeq)"]
    Sync -->|"setLoopRange() / clearLoopRange()"| Seq
    Seq -->|"wait-free resolveLoopBounds()"| Render["Sequencer::render() Sub-Block Clamp"]
    Render -->|"wrap at loop.end"| Safety["MIDI Panic, Filter Reset, Static Auto Reset, Metro Resync"]
    Render -->|"playhead beat"| Scroll["TimelineAutoScroller::computeAutoScrollX()"]
    ASBtn["Transport Auto-Scroll Button (workspace.xml: autoScrollMode)"] --> Scroll
    Scroll -->|"yields if interacting"| Views["Playlist / Piano Roll / Channel Rack Viewports"]
```

## Universal Looper (`Sequencer`)

### Public API

`src/engine/Sequencer.h` exposes a lock-free control surface for UI and tests:

```cpp
void setLoopEnabled(bool enabled) noexcept;
bool isLoopEnabled() const noexcept;
void setLoopRange(double startBeat, double endBeat) noexcept;
void clearLoopRange() noexcept;
std::optional<std::pair<double, double>> getLoopRange() const noexcept;
```

- `setLoopRange(startBeat, endBeat)` validates that both values are finite (`std::isfinite`), `startBeat >= 0.0`, and `endBeat > startBeat`. Any invalid input calls `clearLoopRange()` cleanly.
- Loop range state is held in atomics protected by a writer-release / reader-acquire **seqlock** (`loopRangeSeq`, odd while writing, even when stable):
  - `std::atomic<bool> loopEnabled { true }`
  - `std::atomic<bool> loopRangeActive { false }`
  - `std::atomic<double> loopStartBeat { 0.0 }`
  - `std::atomic<double> loopEndBeat { 0.0 }`
  - `std::atomic<std::uint32_t> loopRangeSeq { 0 }`
- Readers in the audio callback never block or allocate. If a reader observes an odd sequence counter or a mismatch (`seq0 != seq1`), it safely falls back to the full-length range for that block.

### Effective Loop Resolution (`resolveLoopBounds`)

| Mode | Condition | Effective Loop | Notes |
| --- | --- | --- | --- |
| **Offline render** | `isRender == true` | Disabled (`active = false`) | Preserves exact stop-at-end semantics for `WavExport` |
| **Loop off** | `!loopEnabled` | Disabled (`active = false`) | Plays once and stops at `patternEnd` / `songEnd` |
| **Pattern mode** | `!song && fullEnd > 0` with active ruler range and `selStart < fullEnd` | `[selStart, min(selEnd, fullEnd))` (`ranged = true`) | Clamps `selEnd` to `patternEnd`; if `start >= end`, falls back to `[0, fullEnd)` |
| **Pattern mode** | `!song && fullEnd > 0` with no active range (or `selStart >= fullEnd`) | `[0, fullEnd)` (`ranged = false`) | Loops the full active pattern |
| **Song mode** | `song && recActive` | Disabled (`active = false`) | Audio recording suppresses auto-looping |
| **Song mode** | `song && !recActive && fullEnd > 0` with active ruler range and `selEnd > selStart` | `[selStart, selEnd)` (`ranged = true`) | Allowed even when `selEnd > songEnd` |
| **Song mode** | `song && !recActive && fullEnd > 0` with no active range and `beat < fullEnd` | `[startMarker, fullEnd)` (`ranged = false`) | Loops from `songStartBeat` (if `0 <= songStartBeat < fullEnd`, else `0`) to the end of the final bar, including when a block ends right on `fullEnd` |
| **Song mode (parked)** | `song && !recActive` with no active range and `beat >= fullEnd` (unless `beat <= fullEnd + epsilon` with valid `songStartBeat < fullEnd`) | Disabled (`active = false`) | Preserves `beyondSongEnd` parking |

### Starting & Seeking Past `loopEnd`

- **With an explicit ruler range active (`loop.ranged == true`)**: If playback starts or seeks at/past `loop.end`, the sequencer jumps immediately to `loop.start` before gathering events for the sub-block.
- **Without an explicit ruler range (`loop.ranged == false`)**: Seeking past `songEnd` preserves existing `beyondSongEnd` parking behavior so the playhead stays parked past the arrangement tail instead of snapping back to `1:1`.

### Sub-Block Clamping & Wrap Safety (RT-Safe)

To guarantee that pattern notes, audio clips, and automation ramps never straddle a wrap boundary:

1. **Sub-block clamp**: Inside `Sequencer::render()`, each sub-block frame count is clamped to `ceil((loop.end - beat - epsilon) / step)` so the sub-block ends right at `loop.end`.
2. **Pre-gather wrap**: When `beat + epsilon >= loop.end` (or `loop.ranged && beat >= loop.end` on entry), the wrap executes **before** gathering `patternClips`, `audioClips`, and `automationClips` for the next sub-block.
3. **Exact `loop.start` reset & cursor reset**:
   - `beat = loop.start` (zero overshoot carry — every iteration starts at the exact beginning of the loop)
   - `beatRemainder = 0.0` and `previousFrameBeat = loop.start - 2.0 * epsilon`
   - When a wrap occurs inside Song mode's inner frame loop (`frame > 0`), the loop truncates `count = frame` and breaks out cleanly so the next sub-block begins at exact `loop.start` with fresh MIDI panic, pattern, audio, and automation cursors (preventing stale cursors from skipping the first note at `loop.start`).
4. **Proactive disk-stream prefetch**: During Song-mode playback with looping active, `Sequencer::render()` prefetches audio clips overlapping `[loop.start, loop.start + lookaheadBeats]` (`lookaheadBeats = max(1.0, bpm / 30.0)`, `~2 s`) whenever `beat + lookaheadBeats >= loop.end`, using lock-free atomic `StreamSource::prefetch()` so streamed clips at `loop.start` never drop opening frames on wrap.
5. **Mode-specific cleanup**:
   - **Pattern mode**: Repositions `eventIndex` via `after(*events, previousFrameBeat + epsilon)`. During live MIDI overdub (`take != 0`), increments `recordingLoopOffset += (loop.end - loop.start)` so multi-pass takes stay chronologically aligned.
   - **Song mode**: Sets `clipMix->staticAutomationValid = false`, resets `clipMix->clipFilterCount = 0`, and emits clean note-off / `panicMidi = true` so hosted VST3 and MIDI voices do not hang across the jump.
6. **Metronome phase resync**: Recomputes `metroLastBeatIndex` around the wrapped `beat` using `metroBeatStep` and `syncPhaseOffset` so clicks land cleanly on the beat after wrapping.
7. **Auto-stop guard**: Song-mode auto-stop only fires when `!loop.active`.

## Playlist Ruler Selection & Shortcuts

- **Creating / updating a loop range**: Hold **Ctrl** and **Left-drag** along the Playlist bar ruler (`timeSelection`). Dragging right-to-left normalizes automatically to `[lo, hi)`.
  - Hold **Alt** while dragging to bypass grid snap for arbitrary tick precision (clamped to `[0, timelineLimit - 1]`).
  - Moving the pointer within `20 px` of the left (`max(viewX, headerWidth) + 20`) or right (`viewX + viewWidth - 20`) viewport edge gently auto-scrolls the Playlist horizontally during the drag.
  - `PlaylistComponent::onTimeSelectionChanged` fires whenever the selection changes (including clearing to `std::nullopt`) and on `mouseUp` when finishing a ruler drag, updating `Sequencer` via `MainContentComponent::syncSequencerLoopRange()`.
  - When a valid range is selected, the playback **start marker** and seek position move automatically to `loopStart` (in Song mode, or in Pattern mode when `loopStart < patternEnd`, preserving the active mode) so playback starts directly from the beginning of the selected section. Clearing the range leaves the start marker untouched.
- **Cursor-anchored Ctrl+Scroll zooming**: In both the **Playlist** (`pixelsPerBar` `24–420`, `laneHeight` `28–140`) and **Piano Roll** (`pixelsPerBeat` `28–420`, `rowHeight` `10–42`), `Ctrl + Scroll Up/Down` zooms horizontally and vertically together while keeping the exact beat/tick and lane/row under the pointer pinned. Normal scroll without `Ctrl` scrolls normally.
- **Visual feedback**: The ruler and lane highlight draw crisp vertical edge lines and bottom inward bracket ticks at `selX0` and `selX1`, and dim subtly (alpha multiplier `0.45f`) when `loopEnabled` is turned off.
- **Clearing the loop range**:
  - **Ctrl + D** (following the precedence below),
  - **Right-click** or **double-click** on the Playlist ruler,
  - **Tools → Clear time selection** in the Playlist toolbar,
  - Loading or creating a project (`replaceProject()` clears both `timeSelection` and `Sequencer` loop range).

### `Ctrl + D` Precedence (`Shortcut::deselectNotes`)

Preference key remains `"deselectNotes"` with label **"Deselect / Clear loop"**:

1. **Piano Roll note selection** — if focus is in the Piano Roll and one or more notes are selected, clears the note selection.
2. **Playlist loop range** — otherwise, if `playlist.getTimeSelection()` is active, clears the loop range.
3. **Playlist selected clips** — otherwise, if the Playlist is the active pane and clips are selected, clears the clip selection.

## Timeline Autoscroller (`src/ui/TimelineAutoScroller.h`)

The autoscroller is a pure, header-only helper in `namespace musika::ui`:

```cpp
enum class AutoScrollMode : std::uint8_t {
    off = 0,
    page = 1,
    continuous = 2
};

struct AutoScrollMetrics {
    int viewX {};
    int viewWidth {};
    int contentWidth {};
    int fixedHeaderWidth {};
    int playheadX {};
    int leadInPx { 16 };
    int rightMarginPx { 24 };
    float continuousAnchor { 0.35f };
};

inline std::optional<int> computeAutoScrollX(
    AutoScrollMode mode, const AutoScrollMetrics& m) noexcept;
```

### Modes & Geometry

| Mode (`autoScrollMode`) | Value | Behavior |
| --- | --- | --- |
| **Off** | `0` | Always returns `std::nullopt`; view never moves automatically. |
| **Page turn** *(default)* | `1` | Keeps the playhead within `[viewX, viewX + laneWidth - min(rightMarginPx, laneWidth / 4))`. When it exits left or right (including across loop wraps), jumps to `clamp(playheadInLane - min(leadInPx, laneWidth / 6), 0, maxViewX)`. |
| **Continuous** | `2` | Anchors the playhead at `35%` (`continuousAnchor = 0.35f`, clamped `[0.1, 0.8]`) of the visible lane width: `desired = clamp(playheadInLane - anchor, 0, maxViewX)`. |

- Returns `std::nullopt` if `viewWidth <= fixedHeaderWidth + 8`, `maxViewX <= 0`, or the desired scroll position already matches `viewX`.

### Followed Editors & User-Edit Yield

`MainContentComponent::applyAutoScroll()` runs during playback (skipped when stopped, precounting, or `AutoScrollMode::off`) before playhead repaints:

| Editor | Active Mode | Fixed Header Width | Yields When |
| --- | --- | --- | --- |
| **Playlist** | Song mode (`playlistView.isShowing()`) | `108 px` | `playlist.isInteracting()` (seeking, ruler select, clip marquee, clip drag/resize, or automation gesture) |
| **Piano Roll** | Pattern mode (`pianoView.isShowing()`) | `PianoRollComponent::keyWidth` | `piano.isEditing()` |
| **Channel Rack** | Multi-bar Pattern mode (`rackView.isShowing()`) | `348 px` | `rack.isEditingMix()` |

### Transport Controls & Persistence

Both buttons sit in the **Transport** ribbon section (`width: 298 min / 330 pref`, left-to-right button order: **Play**, **Stop**, **Loop**, **Record**, **Pattern/Song**, **Auto-scroll**, with the **Output volume** knob pinned on the far right):

- **Loop** (`loopButton`, `Icon::loop`): Left-click toggles `loopEnabled`, updates `Sequencer`, syncs `playlist.loopEnabled`, repaints the Playlist highlight, and saves `workspace.xml`.
- **Auto-scroll** (`autoScrollButton`, `Icon::autoScroll`):
  - **Left-click**: Toggles between `Off` and the last active mode (`Page turn` or `Continuous`).
  - **Right-click**: Opens a popup menu with **Off**, **Page turn**, and **Continuous follow**, updating both `autoScrollMode` and `lastActiveAutoScrollMode` when non-off.
- **Persistence (`workspace.xml`)**: Stored as attributes on `<workspace>`:
  - `loopEnabled="1"` (boolean, default `true`)
  - `autoScrollMode="1"` (integer `0`/`1`/`2`, default `1` = `Page turn`)
- **No project schema bump**: Loop ranges are session-only and are never written to `.musika` files (project schema remains **v14**).

## Related Specs

- [Workspace UI, Themes & Top Ribbon Specification](WORKSPACE_UI_SPEC.md)
- [User Guide](USER_GUIDE.md)
- [Smoke-Test Checklist](SMOKE_TEST_CHECKLIST.md)
