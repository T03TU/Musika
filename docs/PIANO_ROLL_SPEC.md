# Piano Roll Specification

Musika's Piano Roll (`PianoRollComponent`, `PianoNoteLane`, `PianoRuler`, `PianoRollTransforms`, and `PianoRollTransformDialog`) provides a pattern-decoupled MIDI and per-voice articulation editor synchronized with the `Sequencer`, `ChannelRackComponent`, `hexion::Engine`, and `HostedProcessor`.

## Note Data Model & Serialization

- **Per-Note Flags (`engine::NoteFlags` in `src/engine/Pattern.h`)**:
  - `slide` (`1 << 0`): Marks a non-sounding slide vector note that glides pitch, stereo pan, `modX`, and `modY` of active voices sharing the same `colorGroup` over the slide note's duration.
  - `portamento` (`1 << 1`): Glides the voice's attack pitch from the previous note's pitch in the same `(channel, colorGroup)` over a `55 ms` onset window.
  - `muted` (`1 << 2`): Skips the note during pattern scheduling (`Sequencer`) and renders it dimmed (`0.32` alpha) on the grid.
- **Extended `MidiNoteEvent` Attributes**:
  - `colorGroup` (`uint8_t`, `0..15`): Partitions Slide/Portamento isolation groups and routes VST3 notes/pitch-bend to MIDI Channels `1..16`.
  - `release` (`float`, `0.0..1.0`, default `0.5f`), `modX` (`float`, `0.0..1.0`, default `0.5f`), `modY` (`float`, `0.0..1.0`, default `0.5f`), and `finePitchSemi` (`float`, `-1.20..+1.20` semitones, default `0.0f`).
- **Backward-Compatible Serialization (`ProjectSerializer`)**: `colorGroup`, `release`, `modX`, `modY`, `finePitchSemi`, and `flags` are written as optional JSON properties only when non-default; older projects load with default values cleanly.

## Compact Toolbar Layout (`Pane::piano`)

The Piano Roll toolbar in `MainWindowWorkspace.cpp` compacts controls into **11 items**:

| Control | Contents |
| --- | --- |
| **Channel** (`pianoChannelPicker`) | Direct Channel Rack switcher ComboBox synchronized with `MainContentComponent::refreshChannelPickers()` |
| `Draw`, `Select`, `Split` | Direct primary editing tool icon buttons |
| **Note** (`pianoNoteMenuButton`) | Secondary tools (`Paint`, `Drum Paint`, `Mute`, `Scrub`, `Zoom`), `Slide Mode`, `Portamento Mode`, and **Color Group** submenu (`Channel 1`–`Channel 16`) |
| **View** (`pianoViewMenuButton`) | **Ghost Channels**, **Scale Lock**, **Show Control Lane** toggle, and **Control Lane** selector (`Velocity`, `Note Pan`, `Release`, `Mod X`, `Mod Y`, `Fine Pitch`) |
| **Insert** (`pianoInsertMenuButton`) | **Step Entry** (`Arm / Disarm`, `Step Back`, `Step Forward / Tie`) and **Chord Stamp** submenu (`chords::presets`) |
| **Score** (`pianoScoreMenuButton`) | **Selection** (`Duplicate`, `Delete`, `Select All`), **Algorithmic Tools** (`Quick Quantize`, `Arpeggiator`, `Strumizer`, `Chopper`, `Randomizer`, `Humanize`, `Flip Vertical`, `Legato`, `Limit to Scale`), and **Channel** (`+ Add Instrument...`, `Move Sequence...`, `MIDI Mappings...`) |
| `Snap`, `Zoom`, `Selection` | Direct grid snap selector, horizontal zoom selector, and live selected note count |

## Tools, Visual Overlays & Interactions

- **Editing Tools (`PianoRollComponent::Tool`)**:
  - `draw`: Click empty grid to plot notes (or active chord preset); click/drag existing notes to move or resize from the right edge. Chord stamps never overwrite or trigger on existing note hits.
  - `paint` / `drum`: Drag horizontally to paint consecutive `snap`-length notes or step-length drum hits without duplicating `(pitch, start)`.
  - `select`: Drag marquee selection box or `Shift+Click` to toggle notes. `Ctrl + Left-drag` starts a marquee selection regardless of the active tool (including when starting on top of an existing note), and `Ctrl + Shift + Left-drag` adds intersected notes to the current selection.
  - `split`: Click inside a note to split at snap/pointer, or drag across empty space to draw a vertical slice line (`applySliceLine`) cutting all intersected notes in one commit.
  - `mute` / `scrub` / `zoom`: Click notes to toggle `NoteFlags::muted`; drag horizontally in `scrub` to seek and audition notes under the cursor.
- **Overlays & Popovers**:
  - **Ghost Channels**: Renders translucent notes from sibling channels in the active `Pattern`; `Ctrl+Alt+Click` on a ghost note switches `activeChannel` to that instrument.
  - **Scale Lock**: Snaps drawn and dragged pitches to `scaleRoot` / `scaleMask` via `engine::snapMidiPitch()`.
  - **Slide & Portamento Visuals**: Slide notes render a white bottom-right triangle and dashed Bézier trajectory curves to matching `colorGroup` parent notes; Portamento notes prefix `~` on pitch labels.
  - **Piano Key Audition**: Clicking keys in the vertical keyboard gutter triggers `LiveMidi::preview()` with velocity mapped to horizontal click position; `Sequencer::LiveVoice::auditionRemainingSeconds` (`0.24 s`) auto-releases audition notes so Hexion, VST3, and looping instruments never hang.
  - **Note Properties Popover**: Double-clicking any note opens a `CallOutBox` editor for Velocity, Pan, Release, Mod X, Mod Y, Fine Pitch (`-1.2..+1.2 st`), Slide, Portamento, and Color Group across the current selection.
- **Keyboard Selection & Note Nudging (`MainWindow.cpp`, `PianoRollComponent::keyPressed`)**:
  - `Ctrl + A` / `Ctrl + D` / `Esc`: Select all notes / Deselect all notes (`Shortcut::deselectNotes`) / Clear selection.
  - `Ctrl + B`: Duplicate selected notes (`Shortcut::duplicateNotes`).
  - `Ctrl + Up / Down`: Transpose selected notes `±1` octave (`±12` semitones).
  - `Shift + Up / Down`: Transpose selected notes `±1` semitone.
  - `Ctrl + Left / Right`: Shift selected notes `±1` bar (`±ticksPerBar`).
  - `Shift + Left / Right`: Shift selected notes `±snap` (the active beat/step snap division).

## Per-Note Control Lane (`PianoNoteLane`)

`PianoNoteLane` shares the horizontal scroll/zoom matrix with `PianoRollComponent` and renders color-group-matched lollipop stems for:
- Unipolar lanes: **Velocity**, **Release**, **Mod X**, **Mod Y**
- Bipolar lanes: **Note Pan** (`L 100`..`Centre`..`R 100`, disabled for VST3), **Fine Pitch** (`-120c`..`+120c`)

## Real-Time Audio Engine & Algorithmic Transformers

- **Per-Voice Slide & Portamento Solver (`Sequencer` & `hexion::Engine`)**:
  - Muted notes are skipped in `appendEvents()`.
  - Non-sounding `Slide` notes never spawn oscillators; instead, they drive per-voice linear interpolation (`Sequencer::Voice` for Sampler / Basic Synth and `hexion::Note` via `HostedProcessor::slide()` for Hexion) scoped strictly to active non-released voices sharing `(channel, colorGroup)`.
  - For VST3 instruments, `colorGroup` maps to MIDI Channels `1–16` and Slide notes emit 14-bit `pitchWheel` messages via `HostedProcessor::pitchBend()`.
- **Algorithmic Score Transformers (`PianoRollTransforms.h` & `PianoRollTransformDialog.h`)**:
  - Every tool in **Score → Algorithmic Tools** opens a live-preview `CallOutBox` with **Reset**, **Cancel** (auto-reverts preview state), and **Apply** (commits one `ProjectHistory` undo step):
    - **Quick Quantize**: Grid (`1/64`–`Bar`), Strength, Swing, Start/Duration toggles.
    - **Arpeggiator**: Direction (`Up`, `Down`, `Up-Down`, `Down-Up`, `Random`), Pattern Mode (`Chord Tones`, `Triad`, `7th Chord`, `Octaves`, `Scale Run`), Step Size, Octaves (`1–4`), Gate, Swing, and Re-roll Seed.
    - **Strumizer**: Direction (`Up`, `Down`, `Alternate`), Time Spread, Tension, Velocity Ramp, Preserve Chord End Times.
    - **Chopper**: Division, Acceleration (`50–200%`), Gate, Velocity Ramp, Pan Spread.
    - **Randomizer**: Velocity, Pan, Mod X, Mod Y, Timing Jitter, Pitch Range, Scale Lock, Re-roll Seed.
    - **Humanize**: Stochastic FL-style humanizer using a deterministic Mulberry32 PRNG across **Uniform**, **Triangular** `(U₁+U₂)/2`, and **Quasi-normal** `(U₁+U₂+U₃)/3` (Bates `n=3`) distributions with a live histogram + analytical PDF preview and `Avg |Δ|` stats readout. Mutates **Start Time** (`startTimeRef`: `1/4`, `1/8`, `1/16`, `1/32` beat scaled to `ticksPerBeat = 960`), **Duration** (proportional scaling with `minDuration = 20` tick floor), and **Velocity** (clamped to `[0.05, 1.0]`), each with independent **Range** (`0–100%`) and **Offset** (`-100..+100%`). Skips `NoteFlags::slide` notes by default and respects the active selection (or all notes on the active channel when nothing is selected).
    - **Flip Score**: Vertical (Pitch), Horizontal (Time), Preserve Scale, Custom Pivot.
    - **Legato / Articulate**: Gap/Overlap, Preserve Chords, Extend Last Note to Pattern End.
    - **Limit to Scale & Range**: Root, Scale, Min/Max Pitch, Wrap Out-of-Range by Octaves.
