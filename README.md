# Musika 0.2.0

Musika is a Windows-first digital audio workstation for building sample-based beats. Its C++20 application uses JUCE for the desktop interface, audio device I/O, file decoding, and sample preview.

| Component | Implementation |
| --- | --- |
| Sample Browser | Recursively indexes configured folders, filters by filename, previews audio, and imports selected files as sampler channels. |
| Channel Rack and Piano Roll | Share a project channel list. Each pattern stores 16 step triggers and pitched notes on a four-beat grid. |
| Playlist | Stores one-bar pattern references in a six-lane, 16-bar arrangement. Instances follow edits to their source pattern. |
| Sequencer | Publishes immutable playback snapshots from the message thread. The audio callback schedules sample voices at frame offsets, interpolates pitched samples, and renders stereo buses. |
| Mixer | Routes channels to Master or one of four stereo inserts. Channel controls set gain, pan, and mute. Mixer buses add peak meters. |
| Project files | Versioned JSON manifests store patterns, arrangement, mixer settings, and referenced sample paths. Save replaces the manifest atomically. Legacy 0.1.0 manifests load with sample relinking available. |

## Build and run

Use Windows x64, Visual Studio 2022 with **Desktop development with C++**, CMake 3.22 or later, and Git. The first configure downloads pinned versions of JUCE 8.0.4 and Catch2 3.7.1.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
& .\build\Musika_artefacts\Debug\Musika.exe
```

The test suite covers sequencer timing and rendering, routing and mute, project format compatibility, and library indexing.

See the [user guide](docs/USER_GUIDE.md) for the first-beat workflow and [changelog](CHANGELOG.md) for release history. The [original implementation plan](implementation_plan.md) remains a design reference. VST3 hosting, audio clips, recording, export, and in-app project history are deferred.
