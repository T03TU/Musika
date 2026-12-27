# Hexion synthesizer specification

Add **Hexion** from the Channel Rack instrument menu. The editor opens with **Neuro FM Bass** loaded. Play the on-screen keyboard, draw notes in the Piano Roll, or use Musika’s typing piano or a MIDI controller. Reopen the editor with **Open instrument** in the Channel panel. Hexion’s stereo output follows the channel’s gain, pan, mute, and Mixer destination.

In the Browser, open **PLUGINS → Generators** or search for **Hexion**. Drag it into the workspace or Channel Rack to add a channel and open its editor.

## Editor

| Tab | Controls |
| --- | --- |
| **MAIN** | Draft and Render quality, envelope quality, Gibbs suppression, mono legato, portamento, global pitch, onset softening, unison, master level, and three-band EQ |
| **OP 1–6** | Oscillator, 256-harmonic amplitude and phase editors, and per-operator articulation |
| **FILT 1–3** | Filter topology and response, spline transfer function, serial send, and filter articulation |
| **FX** | Chorus, three stereo delays, and reverb |

The X/Y pad is available on every tab. The matrix stays visible on the right. Drag a dial vertically, use the arrow keys to adjust it by 1%, or double-click to reset it. Hold Shift with the arrow keys for 10% steps. The value and direction appear below the matrix. Drag on the harmonics plot to edit adjacent partials, or use **Partial** and the numeric value for a single partial.

### Window Chrome & Live Theme Sync

`HexionWindow` derives from `PluginWindowFrame` with a custom theme-synced `30 px` title bar (`setUsingNativeTitleBar(false)`) and attach/detach subwindow hosting (title-bar **Detach** `↗` / **Attach** `↙` button or double-click). `HexionEditor::applyTheme(const WorkspaceTheme&)` maps every surface, dial, matrix cell, plot, keyboard, and label to `workspace::PluginColours` so all 9 presets (including light-mode **Daylight Studio**) and custom overrides update live—with zero DSP or runtime performance changes. See [Workspace UI specification](WORKSPACE_UI_SPEC.md).

| Factory patch | Signal and character |
| --- | --- |
| **Neuro FM Bass** | A sine carrier with a 2× modulator, modulator feedback, and a short release |
| **Crystal E-Piano / Bell** | A 7× modulator with a faster modulation decay than the carrier, sent to reverb |
| **Seven-Voice Supersaw** | Seven detuned saw graphs through a low-pass filter, with stereo spread, chorus, and reverb |
| **Acid Saw** | Mono saw with glide and an envelope sweeping the resonant Mango filter |
| **Harp Pluck** | A noise-excited string with damped sustain and reverb |

Choosing a preset recalls the complete patch and keeps the channel’s Draft and Render quality choices. Sound edits mark the selector **Custom patch**. A completed control gesture or preset selection is one project undo step.

## Signal flow and routing

```mermaid
flowchart LR
    Midi["Note, velocity and pan"] --> Voices["Voice and unison allocation"]
    Art["Envelopes, LFOs and mappings"] --> Operators["Six operators with FM and RM"]
    Voices --> Operators
    Operators --> Filters["Three filters and spline shapers"]
    Art --> Filters
    Operators --> Buses["Stereo OUT and FX buses"]
    Filters --> Buses
    Buses --> Decimate["Half-band decimation"]
    Decimate --> Dry["OUT"]
    Decimate --> Wet["Chorus, delays and reverb"]
    Dry --> EQ["Selectable three-band EQ and level"]
    Wet --> EQ
    EQ --> Mixer["Musika Mixer"]
```

| Rows | Columns | Meaning |
| --- | --- | --- |
| OP 1–6 | 1–6, FM mode | Source column modulates the receiving row’s phase. −100% to +100% spans −1 to +1 cycles per unit of source signal. |
| OP 1–6 | 1–6, RM mode | Source column multiplies the receiving row using `1 + depth × (source − 1)`. Depth is bipolar. |
| F1–F3 | 1–6 | Operator-to-filter input levels, 0–100% |
| All | PAN | Row balance, −100% left to +100% right |
| All | FX, OUT | Independent wet-bus and direct-bus sends, 0–100% |

FM reads the previous oversampled operator outputs. RM uses current post-FM, pre-RM samples for all sources, so cycles and diagonal routes evaluate consistently. The operator’s **Modulation** articulation scales its outgoing modulation. **Volume** shapes its audible outputs and sends. The filter **NEXT** control sends a percentage of the filtered and shaped output to the following filter.

## Operators and articulation

The voice derives operator frequency from the MIDI pitch, pitch modulation, operator ratio, and Hz offset. Ratio spans 0.03125×–32× and offset spans ±20 kHz. Both default to 1× and 0 Hz. Initial phase runs from 0 to 1 cycle. **Global phase** aligns the starting phase to the running clock. **Center DC**, **Declick**, and **Band limit** default on.

| Control | Range and behavior |
| --- | --- |
| **SH** | 0–1, from sine through triangle, saw, square, and narrow pulse |
| **TN** | −1 to +1, power-law curvature |
| **SK** | −1 to +1, horizontal phase skew |
| **SN** | 0–1, sine folding amount |
| **FL** | 0–1, harmonic low-pass cutoff. Defaults to 1. |
| **NS** | 0–1, white-noise blend |

The morph controls default to zero except **FL**. **Additive** uses 256 amplitudes from 0 to 1 and phases from −1 to +1 cycles. An inverse FFT builds the band-limited tables. The initial spectrum is a single fundamental. **Gibbs Off** applies a Lanczos sigma taper to additive harmonics. **Pluck** uses a fractional-delay Karplus–Strong string with damping from 0 to 1, initially 0.28. The string’s delay is stored at the host rate and interpolated into oversampled slices. It accepts incoming RM and can source both FM and RM.

The operators each have **Pan**, **Volume**, **Modulation**, **Pitch**, **Phase**, and **Damping** targets. Each filter has **Cutoff**, **Resonance**, **Pan**, and **Volume**. Each target has an envelope, LFO, key curve, velocity curve, unison curve, X curve, Y curve, and per-note random curve. Source depths are bipolar and add together. A depth of zero disables a source. Moving X/Y controls applies a short slew.

- Click the graph to add a point and drag to move it. Right-click a point or select it and press Delete to remove it. Curves support up to 32 ordered points and per-segment tension. Tension and depth range from −1 to +1.
- Envelope time runs from 0 to 32 seconds or beats. Select a point to set or clear sustain or loop markers. Pitch-envelope points can keep the current arpeggio pitch or step one semitone up or down. The pitch envelope maps a modulation value of 1 to one octave.
- LFO settings include speed (0.025–40 Hz or cycles per beat), phase, tension, skew, pulse width, attack (0–10 seconds), and global or per-note timing. A sine is the default LFO waveform. Key, velocity, unison, X/Y, and random curves use normalized horizontal inputs.
- Unison creates 1–9 graphs per note. **Pan**, **Volume balance**, **Sub mix**, **Phase**, and **Envelope spread** range from 0 to 1. **Detune** spans 0–100 cents. The default unison has one voice. Each instrument can render up to 16 note groups and 36 subvoices at once. When the pool is full it replaces released groups first, then the oldest held groups, applying a short de-click decay to prevent pops on stolen voices. Releasing notes whose active volume envelopes have finished and whose output stays silent auto-cull automatically. Mono prioritizes the last held note and uses exponential portamento with a 0–2,000 ms control. **Global pitch envelope** shares pitch-envelope timing across active voices.

## Filters, effects, and master

| Filter family | Modes and behavior |
| --- | --- |
| Chocolate | Trapezoidal state-variable low-pass |
| Lime | Resonant low-pass and high-pass with saturation |
| Vanilla | Low-pass, band-pass, notch, high-pass, all-pass, low shelf, peaking bell, and high shelf |
| Mango | Nonlinear low-pass with drive in the feedback path |
| Cherry | Feedback phaser based on cascaded all-pass stages |

Each filter offers one, two, or three sections with 12, 24, and 36 dB/octave labels, plus two alternate resonance settings for the two-section option. Vanilla low-pass at 24 dB/octave is the default. Cutoff covers 20 Hz–20 kHz (2.4 kHz default), resonance 0–1 (0.20 default), and shelf or peak gain ±18 dB (0 dB default). The waveshaper uses an editable transfer curve—pre-baked into a 512-step lookup table when a patch is compiled—with drive from 0 to 1. Its initial curve is linear and its drive defaults to zero. A filter response plot shows the nominal response at the current control values. Modulation and input-dependent saturation change the audible response.

| Effect | Controls and defaults |
| --- | --- |
| Chorus | 1–9 taps (4), 0–20 ms depth (2.5), 0.05–8 Hz speed (0.30), 1–40 ms base delay (13), spread (0.75), cross-mix (0.20), and wet level (0) |
| Delay 1–3 | 1–4,000 ms time (375) or 1/16–4 beats (3/4), bilateral timing offset ±100 ms (0), feedback 0–94% (35%), Normal/Invert/Ping-pong, 200 Hz–20 kHz feedback low-pass (9.5 kHz), and wet level (0). Delays run in parallel by default. |
| Reverb | Color ±1 (0), low cut 20 Hz–2 kHz (100 Hz), high cut 500 Hz–20 kHz (15 kHz), pre-delay 0–200 ms (18), size (0.70), diffusion (0.70), decay 0.1–12 s (2.4), high damping 500 Hz–20 kHz (6.5 kHz), and wet level (0) |
| Master EQ | Low shelf, peaking bell, and high shelf. Frequencies default to 100 Hz, 1 kHz, and 8 kHz. Each band spans 20 Hz–20 kHz, ±18 dB, and Q 0.2–12. Routing is Off, OUT + FX, OUT, or FX. |

Modulation, spread, diffusion, and wet levels use normalized amounts unless another unit is specified. The master gain spans −60 to +12 dB and defaults to −9 dB. Factory patches can override initial control values.

## Playback quality, project state, and export

The voice graph uses 1×, 2×, 4×, 8×, 16×, 32×, or 64× oversampling and renders in event-chunked, voice-outer blocks. **Draft** applies to playback and defaults to 2× with **HQ Draft envelopes** off; **Render** applies to WAV export and defaults to 8× with **HQ Render envelopes** on. With HQ enabled, dynamic envelopes and LFOs evaluate at host-rate strides (up to 48 kHz); with HQ disabled, they interpolate across 16-host-sample strides. Stereo OUT and FX sends pass through contiguous half-band decimation (skipping unused FX bus decimation) before block-based host-rate effects.

The editor header shows **Audio CPU**, the percentage of the audio buffer deadline consumed by Musika, and **RAM**, Musika’s resident memory on Windows. If Audio CPU approaches 100% while playing chords, try a lower Draft factor, disable HQ Draft envelopes, or reduce unison. Render quality has its own settings.

Projects with Hexion use Musika schema v8 and store a version 1 patch payload in each Hexion channel. It includes the complete controls, harmonics, curves, matrix, and quality settings. WAV export creates independent Hexion runtimes and uses the saved arrangement and Mixer. The export ends at the final Playlist clip. To capture a release or effects tail, leave enough space within the arrangement after the final note.
