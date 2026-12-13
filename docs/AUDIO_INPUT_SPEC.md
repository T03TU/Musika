# Audio Interface, External Input & Disk Recording Specification

Musika supports full-duplex multi-channel audio input (up to 64 physical channels), per-bus input binding in the Mixer, a 5-point recording pickup DSP chain, software monitoring gating, lock-free 32-bit IEEE float WAV disk streaming, and automatic Round-Trip Latency (RTL) + manual Input Delay Compensation (IDC).

## Audio HAL and Playback Tracking

- **Device Initialization (`src/engine/AudioEngine.cpp`)**: `AudioEngine::initialise()` opens up to 2+ input/output channels using saved `<audio>`/`<DEVICESETUP>` preferences from `workspace.xml`, falling back cleanly to `(0, 2)` output-only initialization if no input device is available.
- **Physical Channel Masking**: `AudioEngine` tracks an atomic 64-bit `activeInputMask` from `AudioIODevice::getActiveInputChannels()` and maps physical hardware channels to packed callback pointers in `O(1)` via `std::popcount`, ensuring toggling earlier inputs off never shifts bindings on higher channels.
- **Driver Backends (`CMakeLists.txt`)**: Windows builds enable `JUCE_WASAPI=1` out of the box; macOS uses CoreAudio. Steinberg ASIO on Windows is supported via opt-in CMake flags `-DMUSIKA_ENABLE_ASIO=ON -DMUSIKA_ASIO_SDK_DIR="<path>/common"`.
- **Playback Tracking Modes (`PlaybackTrackingMode`)**:
  - **Driver**: Uses driver-reported `inputLatency + outputLatency` directly.
  - **Hybrid** *(default)*: Uses driver-reported latency when available, falling back to `2 * bufferSize` if the driver reports `0`.
  - **Mixer**: Uses `2 * bufferSize` strictly from the mixer block cadence.

## Mixer Track Input Binding and 5 Pickup Taps

Each `Bus` in `src/engine/Project.h` stores a `MixerInputBinding` (persisted in JSON schema `v9`, while projects with default bindings remain `<= v8`):

| Setting | Behavior |
| --- | --- |
| **Audio input** | `None`, **Stereo Pairs** (`In 1 - In 2` routed to L/R independently), or **Mono** (`In 1` duplicated equally to both L and R). Disabled on `Master` (`bus 0`). |
| **Recording pickup** | `EXT` (raw hardware ADC, pre-sum/pre-FX), `MIX` (external + internal/sends + polarity/swap, pre-FX), `FX` (post-10-slot FX rack), `EQ` (post-3-band Track EQ), `LVL` (post-width/pan/fader). |
| **Software monitor** | `Off` (excluded from Master/sends), `When Armed` (audible only when `recordArmed`), `On` (audible even when transport is stopped). |
| **Always meter external input** | Merges pre-fader hardware input peaks (`extMeters`) into the Mixer strip meter even when `Software monitor` is `Off` or transport is stopped. |
| **Manual IDC** | Per-track offset in `[-48000, +48000]` samples (`netDiscard = baseRtl + manualIdcSamples`). Positive values discard initial samples; negative values prepend exact silent frames. |

## Lock-Free Disk Recording and Playlist Integration

- **Lock-Free SPSC Streaming (`src/engine/AudioRecorder.cpp`)**: Each armed bus writes to a pre-allocated `262144`-frame `juce::AbstractFifo` ring buffer on the audio thread (`0` locks, `0` heap allocations). A background `WriterThread` drains buffers to 32-bit IEEE float WAV files (`1` channel for mono `EXT`, `2` channels otherwise) in `<ProjectDir>/Audio/Recorded/` (or `Documents/Musika/Audio/Recorded/` for unsaved projects).
- **Precount & Transport Sync**: Pressing **Record audio** + **Play** keeps Song-mode transport advancing past `songEnd == 0` while recording is active, captures `actualStartBeat` on the first post-precount frame, and skips precount samples cleanly.
- **Playlist Placement & Undo**: Stopping recording finalizes WAV headers asynchronously, opens `StreamSource`s, appends `AudioAsset`s and non-overlapping Playlist `Clip`s (routing wet `FX`/`EQ`/`LVL` takes to `Master` and `EXT`/`MIX` takes to the source bus), and commits one atomic `ProjectHistory` undo/redo step.
