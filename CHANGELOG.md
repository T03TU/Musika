# Changelog

## Unreleased

- Added a three-band equalizer and live insert panels for EQ, low-pass filtering, compression, reverb, and delay, with draggable graphs, gain reduction metering, and saved effect settings.
- Added workspace tabs, collapsible panels, theme presets, a custom accent colour, and rebindable shortcuts.
- Added Piano Roll multi-selection, group move, duplicate and delete, note splitting, group velocity editing, per-note panning for sampler and Basic Synth channels, and grid panning with a fixed keyboard and bar ruler.
- Added editor maximise and restore, a transport output volume knob, and draggable playheads in the Playlist, Piano Roll, and Channel Rack.
- Added Piano Roll cut, copy, and paste between channels and patterns, tool icons with hover labels, and splitting across selected notes at a shared point.
- Added chord presets with complete voicings and spelled chord tones, including sevenths, extended chords, and altered dominants.

## 0.3.0

- Added the Musika logo to the application and Windows `.musika` project files. Double-click a project in Explorer to open it.
- Added VST3 instruments and mixer effects, plugin scanning in a separate process, native plugin editors, and project recall for plugin settings.
- Added Basic Synth, low-pass filter, compressor, delay, and reverb. The first Piano Roll note in an empty project creates a Basic Synth channel.
- Fixed sample previews continuing after pressing the main Stop button. Added a Stop preview button to the Library.
- Redesigned the workspace around the Playlist, with a docked Mixer, a Library sidebar, dedicated channel controls, and color-coded clips.
- Added multi-bar patterns, Piano Roll zoom and velocity editing, and a scrollable Playlist with overlapping pattern instances and disk-streamed audio clips.
- Added audio trim, split, slip, fades, and relinking. Added independent mixer destinations, expandable inserts, post-fader sends, and peak dBFS meters.
- Added project undo and redo, backward-compatible project schema v2, and cancellable 24-bit stereo WAV export through Master.

## 0.2.0

- Reworked the workspace with a persistent sample browser and dedicated Channel Rack, Piano Roll, Playlist, and Mixer editors.
- Connected imported samples, step triggers, pitched notes, and Playlist instances to the audio callback. Added Pattern and Song playback modes.
- Added channel routing and gain, pan, mute, and meters for Master and four insert buses.
- Added New, Open, Save, and Save As, with unsaved-change prompts and missing-sample relinking. Introduced project schema version 1 with a legacy 0.1.0 reader.
- Added the user guide and automated coverage for playback and project persistence.

## 0.1.0

- Introduced the JUCE desktop shell, directory browser and preview, transport prototype, sequence editors, plugin discovery code, and initial JSON serializer.
