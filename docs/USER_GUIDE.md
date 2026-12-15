# Musika user guide

Use the buttons below the transport to open or focus an editor. The default shortcuts are **F5** for Playlist, **F6** for Channel Rack, **F7** for Piano Roll, and **F9** for Mixer. Drag a pane by its title bar and release it on a highlighted edge to dock it. Release it elsewhere to float it inside the workspace. Drag a divider or a floating pane's lower-right grip to resize. The pane menu also offers docking, floating, and closing. Use **Workspace > Reset layout** to restore the Playlist and docked Mixer.

Use **Library** and **Channel** to collapse or expand the side panels. In Piano Roll, **Velocity** and **Note pan** switch between the note lanes. Click the active lane's button to collapse it. Scroll a pane's toolbar horizontally if its controls extend beyond the window.

Choose **Maximise** in the navigation bar or the pane menu to give the active editor the full workspace. Choose **Restore** to return to the previous dock layout and side panels. The editor buttons let you switch panes while maximised.

Open **Settings** in the transport to choose Slate, Midnight, or Warm Studio. Enter a hex accent colour and click **Apply**, or click **Use preset** to restore the theme's accent. To rebind a command, select its shortcut button and press the new combination. **Esc** cancels capture. **Restore defaults** resets the shortcuts. Musika remembers the theme, shortcuts, and panel states between sessions.

## Set up sound and load samples

1. Open **Audio Settings** (**Settings → Audio**) and choose your Windows output and input devices. Enable stereo output channels and any hardware input channels you plan to record, choose **Playback tracking** (`Driver`, `Hybrid`, or `Mixer`), and verify the live Round-Trip Latency (RTL) readout.
2. In the **Library** Browser, click **+** in the bottom-right footer (or right-click the tree) to add a Sample, Preset, or Project folder. Drag the divider between the Library and the workspace to resize the sidebar.
3. Switch between the six saved view tabs (**ALL**, **PROJECT**, **PLUGINS**, **PRESETS**, **SOUNDS**, **STARRED**) at the top. Each tab remembers its own expanded folders, scroll position, and visual thumbnail setting (right-click a tab to toggle thumbnails or reset the view).
4. Expand **Current project** to inspect live session **History** (double-click to restore a revision), **Patterns**, **Effects**, **Generators**, **Remote control** MIDI links, and in-use **Samples**. Expand **Recent files** for recently used samples, plugins, and projects.
5. Use **TAGS** at the bottom-left to filter by category pills and type in **Search browser...** to narrow the tree—matching subtrees expand automatically. Click the star icon on any item to pin it to **STARRED**.
6. Click an audio file to preview it and inspect its metadata and interactive waveform scrubber in the bottom inspector pane. Click or drag across the waveform to seek, and use **Stop** in the inspector or transport to silence the preview.
7. Scroll with the mouse wheel or the **left-edge micro-scrollbar rail** so rightward drags stay unobstructed. Drag samples into the **Channel Rack** (up to 48 million samples per sampler) or **Playlist** (disk-streamed audio), drag instruments into the **Channel Rack**, drag patterns from **Current project** onto **Playlist** lanes, and drag built-in or VST3 effects onto **Mixer** tracks.

The **Output volume** knob beside **Stop** adjusts what you hear from playback and Library previews. Double-click it to return to 100%. Use the Mixer Master fader to set the level of WAV exports.

## Write patterns

1. Choose a pattern and set its length with the bars menu. The Rack shows 16 sixteenth-note steps per bar. Click a step to add or remove a C5 note in the Piano Roll. Click the keyboard icon to open that channel's Piano Roll. When the row contains a sequence the step grid cannot represent, such as layered or off-grid notes, a single preview shows the notes' pitches, starts, and lengths. Click the preview to open the Piano Roll at that time.
2. In **Pattern mode**, press **Play** to loop the selected pattern. **Pause** holds the playhead and **Stop** returns it to the beginning. Drag the playhead on the Piano Roll ruler or along the beat numbers in the Channel Rack to choose a new playback position.
3. Open **Piano Roll** and select a channel. In an empty project, drawing a note creates a **Basic Synth** channel. Samplers play their original pitch at C5 (projects saved before schema v12 retain C4). Use **Draw** to insert notes or drag their right edges to resize them. Middle-drag or Alt-drag to pan the grid. Use snap and zoom for detailed edits.
4. Use **New Pattern**, **Duplicate**, and **Rename** to build variations. Pattern instances in the Playlist follow their source. Right-click a pattern instance and use **Make Unique** to give that instance an independent copy.

Use the checkbox at the far left of a Rack row to enable or mute the channel. Drag the adjacent pan knob to change its stereo position, or double-click to centre it. Both controls use the same settings as the Channel panel.

Click **...** (or right-click a channel row) to manage channels in the Rack: choose **Rename, color & icon...** (or press **F2** with the Channel Rack active) to set a custom name (up to 80 characters), pick from 18 colour swatches (or **Auto**), and choose from 20 vector icons; use **Replace** to swap an instrument/sampler in place, **Duplicate** to clone a channel, **Delete** to remove it, or **Steps** to fill or rotate steps. You can also drag an audio sampler row from the Rack directly onto the Playlist to place it as a clip. See the [Channel Rack specification](CHANNEL_RACK_SPEC.md) for details.

Choose **Hexion** from the instrument menu to add the six-operator synthesizer. Use the editor keyboard or the Piano Roll to audition the factory patches. Reopen the editor with **Open instrument** in the Channel panel. See the [Hexion synthesizer specification](HEXION_SYNTH_SPEC.md) for the routing matrix, sound-design controls, and Draft and Render settings.

### Shape samples with the Channel Sampler

- Double-click any sampler row's name in the **Channel Rack** (or click **Sampler** in the **Channel** inspector, choose **Open Sampler...** in the row `...` menu, or double-click any **Playlist Audio Clip** / right-click → **Open in Channel Sampler...**) to open the 3-tab **Channel Sampler** window (**SMP**, **INS**, **MISC**) with live linked editing across the Rack and Playlist. See the [Channel Sampler specification](CHANNEL_SAMPLER_SPEC.md) for DSP details.
- **Header strip**: Toggle **ON**, drag **PAN**, **VOL**, **PITCH**, or drag/scroll the **RANGE** (`1–48` semitones) and **TRACK** (`--` Master or `Insert 1–N`) LCD readouts. Changes stay synchronized with the Channel Rack, Channel inspector, and linked Playlist Audio Clips.
- **File & Waveform Viewport**: Drop an audio file onto the window (or click the folder icon) to swap the sample, click the magnifying glass icon to locate it in the Library Browser, or click **×** to unload. Left-click anywhere on the bottom waveform to audition from that exact position through the assigned Mixer insert, and click **Stop Audition** (the square stop button beside the waveform, or right-click → **Stop audition**) to silence auditioning immediately. Scroll the mouse wheel over the waveform to zoom horizontally, and click the `16 []` badge to toggle tempo-sync length snapping.
- **Precomputed Effects vs. Playback**: Controls under **Precomputed effects** (**Tools** tab: `Remove DC offset`, `Reverse polarity`, `Normalize`, `Fade stereo`, `Reverse`, `Swap stereo`, `SMP START`, `LENGTH`, `IN`, `OUT`, `CROSSFADE`, `TRIM`; **Valve** tab: `BOOST`, `CLIP`, `EQ`, `RM MIX`/`FRQ`, `CUT`/`RES`, `REVERB`, `ST DEL`, `POGO`) process a cached RAM buffer once on commit at zero runtime CPU cost and update the waveform immediately. Enabling **Keep on disk** bypasses and dims precomputed effects. Controls under **Playback** (`START OFFSET`, loop `START`/`END`, `Use loop points`, `Ping pong loop`) and **Declicking mode** run in real time per voice.
- **Time Stretching**: Right-click the **TIME** knob to tempo-lock a sample (`Autodetect`, `1 beat`, `2 beats`, `1–4 bars`) and select **Resample**, **Stretch**, **Stretch Pro** (with **FORMANT**), **e3 generic**, **e3 mono**, **Slice stretch**, or **Slice map**. Heavy offline stretches process asynchronously on a background thread (`Processing audio...`) without freezing the UI.
- **INS & MISC Tabs**: Switch to **INS** to shape **Pan**, **Vol**, **Mod X**, **Mod Y**, and **Pitch** with DAHDSR envelopes, tempo-synced LFOs, and a multi-mode SVF filter. Switch to **MISC** to configure **CUT / CUT BY** choke groups (e.g., closed hi-hat cutting open hi-hat, or overlapping 808 notes), **MAX POLY**, **Portamento**, and **Root Note**.
- **Power Shortcuts**: Middle-click or double-click any rotary knob to reset it to its default value, hold **Ctrl** while dragging for 10× fine precision, and press **Esc** to close the window.

### Automate controls with Automation Clips

- **Create & Link Clips**: Right-click any automatable native control (Channel Rack gain/pan/mute, Mixer faders/pan/mute/EQ/FX, Channel Sampler knobs, Hexion parameters, or built-in Effect controls) or global **BPM**, and choose **Create automation clip** or **Link to existing automation clip**. For hosted VST3 instruments or effects, tweak a parameter in the plugin UI and choose **Playlist Tools → Last tweaked**. You can also expand **Current project → Generators** or **Effects** in the Browser to create/link from parameter trees, or right-click a Playlist Audio Clip and choose **Automate → Volume** or **Panning**.
- **Inline Playlist Editing**: Use the Playlist toolbar's **Clip focus** selector (`Audio`, `Automation`, `Pattern`) to bring Automation Clips to the foreground when clips overlap. `Ctrl+Drag` on the Playlist ruler to scope new clips to a time selection (right-click/double-click the ruler or use **Tools → Clear time selection** to clear it). Press **Home** to zoom-fit the selected automation clip or arrangement horizontally. Right-click inside an automation clip body to insert nodes, drag midpoint tension handles (double-click or right-click → **Reset tension** to reset), and right-click a node or tension handle to pick from all **11 curve modes** (`Single Curve`, `Double Curve`, `Alt Single Curve`, `Alt Double Curve`, `Hold`, `Stairs`, `Smooth Stairs`, `Pulse`, `Wave`, `Half Sine`, `Smooth`). Toggle **STEP** (`Shift`+right-click/drag for `Hold` steps) and **SLIDE** in the Playlist toolbar, `Ctrl+Drag` inside a clip body for marquee multi-point selection (`Shift` toggles, `Delete`/`Backspace` removes), hold `Shift` (lock value), `Ctrl` (lock tick), or `Alt` (bypass snap) while dragging nodes, and right-click a clip header → **Make Unique** to clone the curve independently.
- **Floating Automation Clip Window**: Double-click an automation clip header or an **Automation** filter row in the Channel Rack to open its floating **Automation Clip** window. Adjust `MIN`/`MAX` output range, `TIME` (`0.25x–4.00x`), `ROOT NOTE`, and the 5-parameter tempo-synced **LFO** (`SPD`, `TENS`, `AK`, `NW`, `LVL`) with **Multiply** / **Add** combiner mode. Use **Options** (or the quick pills) for `Copy state`, `Paste state`, `Flip vertically`, `Scale levels...`, `Normalize levels`, `Decimate points...`, `Smooth up`, `Create sequence...`, and `Analyze audio file...`. Under **Target Links**, manage 1-to-N targets, edit per-link **Mapping Formula** expressions and **De-zipper Smoothing (ms)** via **Formula**, or click **Locate**, **Animate**, **Convert to Events**, and **Select in Playlist**.
- **Note-Gate Triggering & Initialized Controls**: Place notes in the Piano Roll on an Automation Clip channel to trigger and pitch-transpose its playback relative to `ROOT NOTE`. Created or linked parameters automatically store a baseline entry under Browser **Current project → Patterns → Initialized controls** (you can disable this in **Settings → Workspace** with **Auto-initialize controls when creating or linking automation**). See the [Automation Clips specification](AUTOMATION_CLIPS_SPEC.md) for architecture and formula reference details.

### Play and record with MIDI

- Open the **Settings** gear and choose **MIDI**, or press **F10** to go directly there. Enable your controller and play a key to check that **Notes received** increases. Choose an instrument in the Rack to hear it through its mixer route. Musika remembers enabled inputs and reconnects when Windows reports the same device identifier.
- If the controller is missing, reconnect it and select **Rescan**. If Musika finds the input but cannot open it, close other MIDI apps using the device and rescan. If Windows reports a device problem, use **Device Manager** in the MIDI tab to inspect the device.
- Turn on **Typing piano** (**Ctrl+T**) to use the computer keyboard. The `Z` row starts at C4 and the `Q` row at C5 by default. Use Numpad `2`–`8` or **Piano input** to set the octave. The input menu also provides velocity, chromatic and scale layouts, major and minor triads, and drum pads on `1234`, `QWER`, `ASDF`, and `ZXCV`. With typing piano on, the default Split shortcut is **Shift+S**.
- Open **Piano input** to choose a root and scale. The Piano Roll highlights in-scale pitches, and **Snap incoming notes to scale** constrains external MIDI and the chromatic typing layout to that scale.
- While stopped or paused, arm **Step entry** (**Ctrl+E**) in the Piano Roll. Play and release a note or chord to enter it. Use **Forward / tie** or Numpad `*` to skip an empty step or extend the pitches still held. Use **Back** or Numpad `/` to move back. Click the ruler to set the cursor. **Free** snap uses sixteenth-note steps.
- For a live take, switch to **Pattern mode**, select an instrument, click **Record notes**, and press **Play**. Loop passes add to the same pattern. Enable **Quantize recorded note starts** in **Piano input** to use the Piano Roll snap, or choose **Free** for unquantized onset timing. Stop or pause to commit the take in one undo action.
- Use **MIDI mappings** (**Ctrl+J**) to route a device and MIDI channel to the selected instrument. A specific channel assignment takes precedence over **Any MIDI channel** for that device. Project CC links control their saved targets. Global links control the selected instrument when the Rack or Piano Roll has focus, or Master gain when the Mixer has focus. For batch learn, start a project or global batch, queue targets in order, choose **Listen for controls**, then move each hardware control in that order. With **Pickup** on, move a mapped control across the current value to take over.

### Edit notes in the Piano Roll

- Choose **Select** and drag a box around notes, or Shift-drag from an empty area to add to your selection. Shift-click toggles individual notes. **Ctrl+A** selects all notes on the active channel, and **Esc** clears the selection.
- Use **Ctrl+X** to cut or **Ctrl+C** to copy selected notes. Point at the destination on the grid and press **Ctrl+V** to align the first note to snap. You can switch channels or patterns before pasting. With the pointer outside the grid, copied notes retain their original timing and cut notes go to the pattern playhead or the start of the visible grid. Pasting preserves relative timing, pitch, length, velocity, and pan.
- Drag a selected note to move the group. Use **Delete** to remove the selection or **Duplicate** (**Ctrl+D**) in the Piano Roll toolbar to place a copy after it. Increase the pattern length if the copy needs more room. Right-click a note to delete it individually.
- Hover over the Piano Roll tool icons to see **Draw**, **Select**, and **Split**. Choose **Split** and click inside a note. The tool uses snap when the snapped point falls inside the note and otherwise splits at the click. Clicking a selected note also splits the other selected notes that cross that point. Press **S** to split each selected note at its own midpoint.
- Choose a chord preset beside the tool icons, then click its root pitch and starting time on the grid. Musika draws the complete chord and shows its note spelling in the status bar. Choose **Single note** to return to drawing individual notes.
- Drag a stem in the **Velocity** lane to adjust the note's velocity. Open **Note pan** for Basic Synth and sampler notes, then drag up for left, down for right, or to the middle line for centre. Drag a selected stem to apply the value across the selection. Use **Pan** in the **Channel** panel for the whole channel, including VST3 instruments. Double-click the channel control to centre it.

## Add instruments and effects

- Use **File > Scan installed VST3 plugins** or **Scan a VST3 folder** to build the plugin list. Open **+ Instrument** in the Rack or Piano Roll and choose **Basic Synth** or a scanned VST3 instrument. Use **Open instrument** in the Channel panel to reopen its plugin window.
- Choose **Effects** on a Mixer strip and select **Add built-in effect** or **Add VST3 effect**. Built-in effects open their controls when added. To reopen one, select its slot and choose **Open controls**. The window title shows which insert it controls. The same menu lets you bypass, reorder, or remove effects, and open a VST3 effect's own editor.
- Mixer effects run in slot order before the strip fader and sends. Musika hosts mono or stereo VST3 main buses. Projects save plugin settings and require the matching installed and scanned VST3 when reopened.

### Shape an insert while it plays

Drag a knob or type a value in its readout. The change is audible during playback. Double-click a knob to reset it. Each drag creates one undo step. Playback, undo, redo, and save shortcuts also work in the effect window. Use **Bypass** to compare the processed signal with the input, or **Wet mix** to blend them.

| Effect | Controls and visual feedback |
| --- | --- |
| Equalizer | Three bell bands with independent frequency, gain, and Q. Drag each band's colour-matched node horizontally for frequency and vertically for gain. |
| Low-pass filter | Cutoff, resonance, 6/12/24 dB-per-octave slope, and drive. The graph shows the linear frequency response. Drag the node to set cutoff and resonance. The 6 dB mode has a fixed resonance response. |
| Compressor | Threshold, ratio, attack, release, knee, and makeup gain. The transfer curve shows the steady-state output level, and the meter shows gain reduction during playback. |
| Reverb | Room size, decay, pre-delay, and damping. Drag the handle on the front corner of the room to resize it. |
| Delay | Free time or tempo-synced note divisions, feedback, echo tone, and stereo spread. Drag the echo handle horizontally to change time or division and vertically to adjust feedback. The two colours show left and right taps. |

### Record external audio

1. Open **Settings → Audio** and enable the hardware input channels on your audio interface. Check the live **Round-Trip Latency (RTL)** readout and choose **Playback tracking** (`Driver`, `Hybrid`, or `Mixer`).
2. Open the **Mixer** (**F9**), select an **Insert** track, and switch to the **Track** inspector tab.
3. Choose an **Audio input**: pick **Mono** (`In 1`, `In 2`) for solo microphones or DI guitars (duplicated evenly to Left and Right), or **Stereo Pairs** (`In 1 - In 2`) for true stereo hardware sources. (`Master` does not bind external hardware inputs, but can be armed to record `MIX`/`FX`/`EQ`/`LVL` mixdowns.)
4. Choose a **Recording pickup** tap:
   - **EXT**: Raw hardware ADC input only (pre-mix, pre-effects, pre-EQ, pre-fader) — recommended for vocals and guitars so live monitoring effects are not baked into the WAV file.
   - **MIX**: External input summed with internally routed tracks and pre-FX polarity/swap, before insert effects.
   - **FX**: Post-insert effects rack (slots 1–10), before Track EQ.
   - **EQ**: Post-Track EQ, before stereo width, pan, and fader.
   - **LVL**: Final post-fader, post-pan stereo output.
5. Set **Software monitor** (`Off`, `When Armed`, or `On`). When using your audio interface's hardware direct-monitor knob, set **Software monitor** to **Off** to avoid comb filtering, and enable **Always meter external input** to keep pre-fader input levels visible on the strip meter.
6. Arm one or more Mixer strips with the circular **Record arm** button, optionally enable **Recording precount** (**Ctrl+P**), click **Record audio** in the top transport bar, and press **Play**. Press **Stop** to save 32-bit float WAV takes under `Audio/Recorded/` and place latency-aligned clips on the Playlist (undoable with **Ctrl+Z**). Use **Manual IDC** in the Track inspector if a driver requires extra sample-level offset trimming.

See the [Audio Input and Recording specification](AUDIO_INPUT_SPEC.md) for DSP tap order and latency compensation details.

## Arrange and mix

1. Click an empty part of a Playlist lane to place the active pattern. Drag a clip to move it in time or between lanes. To layer clips on one lane, place them separately and drag one over the other. Use **+ Lane** to add a lane and double-click a lane name to rename it.
2. Drop audio from the Library or Explorer onto the Playlist. Drag a clip's left or right edge below the top fade area to trim. Drag inward from either top corner to fade and Alt-drag to slip the source within a trimmed clip. Right-click to split at the cursor, duplicate, delete, or change the mixer destination. Audio keeps its playback speed when you change the tempo.
3. Use **Song mode** for arrangement playback. Click or drag the playhead on the Playlist ruler to seek independently of clip snap. The ruler stays visible when you scroll down. Playback ends at the last clip boundary.
4. Route a sampler or instrument using **Mixer destination** in the Channel panel or the routing dropdown on its Rack row. Unnamed Insert tracks automatically take the name of the first routed channel (and update when that channel is renamed). Right-click any Mixer strip header and choose **Rename track...** to set a custom name, or **Reset name** to restore automatic naming. Use **+ Insert** in the Mixer to add buses. Resize or close the Mixer pane to give the Playlist more room. Each new insert sends to Master by default. Use **Sends** to change route gains. Enter 0% to remove a send. For a submix, send each source insert to the submix insert and remove its direct Master send.
5. Check the Master meter when mixing. If peak levels exceed 0 dBFS, lower the relevant channel, insert, or Master fader.

## Save, relink, and export

- Use **File → About Musika...** to check your installed version, copyright, GNU AGPL-3.0 license terms, Corresponding Source repository link, and third-party component notices (`LICENSE.txt`, `NOTICE.md`, and `Licenses/`).
- Use **File → Save** to create a `.musika` project. Launch Musika once to register its project icon and double-click `.musika` projects in Windows Explorer to open them. An asterisk marks unsaved edits. Use **Ctrl+Z** to undo and **Ctrl+Y** or **Ctrl+Shift+Z** to redo during the session.
- **Autosave and backups**: Under **Settings → File** (**F10**), choose an **Autosave** frequency (`Occasionally` every 10 minutes by default), **Location** (`Save to the project data folder if there is one` or `Always save to the global folder`), and **Maximum** retained backups (`1–999`, default `100`). Timed modes other than **Frequently** defer disk writes while audio is playing and flush when playback stops; **Frequently** also snapshots before loading or scanning VST3 plugins. Use **File → Revert to last backup** or **Browser → Current project → Backups** to reopen an earlier snapshot.
- **User data folder and external tools**: Configure your portable **User data folder** (default `Documents\Musika`) for recorded audio, backups, templates, and presets, manage up to 30 **Browser extra search folders** with custom aliases, or register up to 10 **External tools** (setting a **Default editor** enables **Open in audio editor** from the Browser, Playlist audio clips, and Channel Sampler). See the [File Settings specification](FILE_SETTINGS_SPEC.md).
- To move a project, place its media in a folder beside the manifest before importing and copy the whole project folder. Media outside that folder is saved by absolute path. Older `.musika` projects still open with their original effect processing and pitching (up through schema v12, automatically writing only the lowest schema version needed for the features in use). Changing a sound control on an older insert switches it to the new processing for that effect.
- For missing sampler media, select the channel and use **Relink**. For Playlist audio, right-click the affected clip and choose **Relink audio source**. Use audio at the original sample rate and with at least the original number of frames to preserve the edit boundaries.
- Use **File → Export Song as WAV** and choose 48 or 44.1 kHz. Both export stereo 24-bit PCM through the Master mix from the beginning to the final clip boundary. Export requires the media and plugins used by the arrangement and runs independently of the live transport. Use **Cancel export** in the status area to stop it.

## Troubleshooting

| If you see or hear | Check |
| --- | --- |
| Browser preview plays but the song is silent | Confirm that the sampler has notes or steps and that Song mode has Playlist clips. |
| An insert meter moves but the output is silent | Check its sends to Master, then check Master gain, mute, and the output device. |
| Audio streaming fell behind | Let the clip cache warm after a seek. If gaps recur, try increasing the device buffer or moving the audio to a local drive. |
| A sample or clip fails to import | Try a mono or stereo PCM WAV. Put long recordings on the Playlist. |
| A mono mic only plays in the left ear | In the Mixer Track Inspector, switch **Audio input** from the **Stereo Pairs** section (`In 1 - In 2`) to **Mono** (`In 1`). |
| Live monitoring sounds hollow or phasey | Hardware direct monitoring and **Software monitor** are both active. Set **Software monitor** to **Off** or turn down the interface's Direct/MIX knob. |
| You need to recover an earlier project state | Use **File → Revert to last backup** or expand **Browser → Current project → Backups** to open a timestamped autosave/overwrite snapshot. |
| Missing samples, stale thumbnails, or OneDrive delays | In **Settings → File**, relocate **User data folder** away from OneDrive-synced `Documents` to a local SSD path, or expand **Troubleshooting...** and click **Reset browser cache**. |
