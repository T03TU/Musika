# Musika user guide

Use the tabs below the transport to switch editors. The default shortcuts are **F5** for Playlist, **F6** for Channel Rack, **F7** for Piano Roll, and **F9** for Mixer. Use **Library**, **Channel**, and **Mixer dock** to collapse or expand the panels available in each editor. In Piano Roll, **Velocity** and **Note pan** switch between the note lanes. Click the active lane's button to collapse it.

Open **Settings** in the transport to choose Slate, Midnight, or Warm Studio. Enter a hex accent colour and click **Apply**, or click **Use preset** to restore the theme's accent. To rebind a command, select its shortcut button and press the new combination. **Esc** cancels capture. **Restore defaults** resets the shortcuts. Musika remembers the theme, shortcuts, and panel states between sessions.

## Set up sound and load samples

1. Open **Audio Settings** and choose your Windows output device. Enable two output channels for stereo.
2. In the **Library**, choose **+ Folder** to index a sample library. Search by filename and click a file to preview it. Use **Stop preview** in the Library or **Stop** in the transport to end the preview.
3. Drag a sample into the **Channel Rack**, or select **Add to Rack**. Sampler channels load up to 8 million frames per file. For longer mono or stereo files, drop them directly onto the **Playlist** to stream from disk.

## Write patterns

1. Choose a pattern and set its length with the bars menu. The Rack shows 16 sixteenth-note steps per bar. Click a step to toggle it.
2. In **Pattern mode**, press **Play** to loop the selected pattern. **Pause** holds the playhead and **Stop** returns it to the beginning.
3. Open **Piano Roll** and select a channel. In an empty project, drawing a note creates a **Basic Synth** channel. Samplers play their original pitch at C4. Use **Draw** to insert notes or drag their right edges to resize them. Middle-drag or Alt-drag to pan the grid. Use snap and zoom for detailed edits.
4. Use **New Pattern**, **Duplicate**, and **Rename** to build variations. Pattern instances in the Playlist follow their source. Right-click a pattern instance and use **Make Unique** to give that instance an independent copy.

### Edit notes in the Piano Roll

- Choose **Select** and drag a box around notes, or Shift-drag from an empty area to add to your selection. Shift-click toggles individual notes. **Ctrl+A** selects all notes on the active channel, and **Esc** clears the selection.
- Drag a selected note to move the group. Use **Delete** to remove the selection or **Duplicate** (**Ctrl+D**) in the Piano Roll toolbar to place a copy after it. Increase the pattern length if the copy needs more room. Right-click a note to delete it individually.
- Choose **Split** and click inside a note to cut it at the snapped point. Use finer snap or **Free** for short notes. Press **S** to split each selected note at its midpoint.
- Drag a stem in the **Velocity** lane to adjust the note's velocity. Open **Note pan** for Basic Synth and sampler notes, then drag up for left, down for right, or to the middle line for centre. Drag a selected stem to apply the value across the selection. Use **Pan** in the **Channel** panel for the whole channel, including VST3 instruments. Double-click the channel control to centre it.

## Add instruments and effects

- Use **File > Scan installed VST3 plugins** or **Scan a VST3 folder** to build the plugin list. Open **+ Instrument** in the Rack or Piano Roll and choose **Basic Synth** or a scanned VST3 instrument. Use **Open instrument** in the Channel panel to reopen its plugin window.
- Choose **Effects** on a Mixer strip to add a low-pass filter, compressor, delay, reverb, or a scanned VST3 effect. The menu lets you edit the wet mix, bypass, reorder, or remove an effect. Open a VST3 effect's plugin window for its own controls.
- Mixer effects run in slot order before the strip fader and sends. Musika hosts mono or stereo VST3 main buses. Projects save plugin settings and require the matching installed and scanned VST3 when reopened.

## Arrange and mix

1. Click an empty part of a Playlist lane to place the active pattern. Drag a clip to move it in time or between lanes. To layer clips on one lane, place them separately and drag one over the other. Use **+ Lane** to add a lane and double-click a lane name to rename it.
2. Drop audio from the Library or Explorer onto the Playlist. Drag a clip's left or right edge below the top fade area to trim. Drag inward from either top corner to fade and Alt-drag to slip the source within a trimmed clip. Right-click to split at the cursor, duplicate, delete, or change the mixer destination. Audio keeps its playback speed when you change the tempo.
3. Use **Song mode** for arrangement playback. Click the Playlist ruler to seek to the grid position. Playback ends at the last clip boundary.
4. Route a sampler using **Mixer destination** in the Channel panel. Use **+ Insert** in the docked or full Mixer to add buses. Use **Mixer dock** to give the Playlist more room. Each new insert sends to Master by default. Use **Sends** to change route gains. Enter 0% to remove a send. For a submix, send each source insert to the submix insert and remove its direct Master send.
5. Check the Master meter when mixing. If peak levels exceed 0 dBFS, lower the relevant channel, insert, or Master fader.

## Save, relink, and export

- Use **File → Save** to create a `.musika` project. Launch Musika once to register its project icon and double-click `.musika` projects in Windows Explorer to open them. An asterisk marks unsaved edits. Use **Ctrl+Z** to undo and **Ctrl+Y** or **Ctrl+Shift+Z** to redo during the session.
- To move a project, place its media in a folder beside the manifest before importing and copy the whole project folder. Media outside that folder is saved by absolute path. Older `.musika` projects still open. Projects with instruments or effects use schema version 3.
- For missing sampler media, select the channel and use **Relink**. For Playlist audio, right-click the affected clip and choose **Relink audio source**. Use audio at the original sample rate and with at least the original number of frames to preserve the edit boundaries.
- Use **File → Export Song as WAV** and choose 48 or 44.1 kHz. Both export stereo 24-bit PCM through the Master mix from the beginning to the final clip boundary. Export requires the media and plugins used by the arrangement and runs independently of the live transport. Use **Cancel export** in the status area to stop it.

## Troubleshooting

| If you see or hear | Check |
| --- | --- |
| Browser preview plays but the song is silent | Confirm that the sampler has notes or steps and that Song mode has Playlist clips. |
| An insert meter moves but the output is silent | Check its sends to Master, then check Master gain, mute, and the output device. |
| Audio streaming fell behind | Let the clip cache warm after a seek. If gaps recur, try increasing the device buffer or moving the audio to a local drive. |
| A sample or clip fails to import | Try a mono or stereo PCM WAV. Put long recordings on the Playlist. |
