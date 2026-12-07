# Musika 0.3.0

Musika is a Windows-first digital audio workstation for sample-based music. It uses C++20 and JUCE for the desktop interface, audio devices, and media decoding.

| Component | Implementation |
| --- | --- |
| Browser | Indexes sample folders, filters filenames, previews audio, and supports drag and drop into the Rack or Playlist. |
| Channel Rack and Piano Roll | Share sampler, Basic Synth, and VST3 instrument channels across reusable patterns of up to 16 bars. Edit steps, notes, snap, and velocities. |
| Playlist | Arrange overlapping pattern instances and streamed audio clips on independent lanes. Move, trim, split, slip, fade, duplicate, or relink audio. |
| Playback and Mixer | Schedules events from tick-based patterns. Streams audio from disk and routes stereo float audio through Master and up to 125 inserts with gain-controlled sends, built-in and VST3 effects, and peak meters. |
| Projects and Export | Version 2 projects retain media references and open older Musika projects. Undo and redo track session edits. Export the song to stereo 24-bit WAV. |

## Build and run

Use Windows x64, Visual Studio 2022 with **Desktop development with C++**, CMake 3.22 or later, and Git. The first configure downloads pinned versions of JUCE 8.0.4 and Catch2 3.7.1.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
& .\build\Musika_artefacts\Debug\Musika.exe
```

See the [user guide](docs/USER_GUIDE.md) for the first-song workflow and the [changelog](CHANGELOG.md) for release history. Automation, input recording, and time-stretching are future milestones.
