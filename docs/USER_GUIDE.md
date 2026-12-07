# Musika user guide

Musika opens in the Playlist with a docked Mixer and the sample Library on the left. Use the workspace buttons to switch editors. **F5** opens Playlist, **F6** Channel Rack, **F7** Piano Roll, and **F9** Mixer. In the Rack and Piano Roll, use the Channel panel on the right to select and route a sampler or instrument.

## Set up sound and load samples

1. Open **Audio Settings** and choose your Windows output device. Enable two output channels for stereo.
2. In the **Library**, choose **+ Folder** to index a sample library. Search by filename and click a file to preview it. Use **Stop preview** in the Library or **Stop** in the transport to end the preview.
3. Drag a sample into the **Channel Rack**, or select **Add to Rack**. Sampler channels load up to 8 million frames per file. For longer mono or stereo files, drop them directly onto the **Playlist** to stream from disk.

## Write patterns

1. Choose a pattern and set its length with the bars menu. The Rack shows 16 sixteenth-note steps per bar. Click a step to toggle it.
2. In **Pattern mode**, press **Play** to loop the selected pattern. **Pause** holds the playhead and **Stop** returns it to the beginning.
3. Open **Piano Roll** and select a channel. In an empty project, clicking the note grid creates a **Basic Synth** channel and adds the first note. Samplers play their original pitch at C4. Click to draw a note, drag it to move it, or drag its right edge to resize it. Right-click or select and press **Delete** to remove it. Drag a stem in the **Velocity** lane to adjust that note's level. Use the snap and zoom menus for detailed edits.
4. Use **New Pattern**, **Duplicate**, and **Rename** to build variations. Pattern instances in the Playlist follow their source. Right-click a pattern instance and use **Make Unique** to give that instance an independent copy.

## Add instruments and effects

- Use **File > Scan installed VST3 plugins** or **Scan a VST3 folder** to build the plugin list. Open **+ Instrument** in the Rack or Piano Roll and choose **Basic Synth** or a scanned VST3 instrument. Use **Open instrument** in the Channel panel to reopen its plugin window.
- Choose **Effects** on a Mixer strip to add a low-pass filter, compressor, delay, reverb, or a scanned VST3 effect. The menu lets you edit the wet mix, bypass, reorder, or remove an effect. Open a VST3 effect's plugin window for its own controls.
- Mixer effects run in slot order before the strip fader and sends. Musika hosts mono or stereo VST3 main buses. Projects save plugin settings and require the matching installed and scanned VST3 when reopened.

## Arrange and mix

1. Click an empty part of a Playlist lane to place the active pattern. Drag a clip to move it in time or between lanes. To layer clips on one lane, place them separately and drag one over the other. Use **+ Lane** to add a lane and double-click a lane name to rename it.
2. Drop audio from the Library or Explorer onto the Playlist. Drag a clip's left or right edge below the top fade area to trim. Drag inward from either top corner to fade and Alt-drag to slip the source within a trimmed clip. Right-click to split at the cursor, duplicate, delete, or change the mixer destination. Audio keeps its playback speed when you change the tempo.
3. Use **Song mode** for arrangement playback. Click the Playlist ruler to seek to the grid position. Playback ends at the last clip boundary.
4. Route a sampler using its destination menu in the channel toolbar. Use **+ Insert** in the docked or full Mixer to add buses. Use **Hide mixer** to give the Playlist more room. Each new insert sends to Master by default. Use **Sends** to change route gains. Enter 0% to remove a send. For a submix, send each source insert to the submix insert and remove its direct Master send.
5. Check the Master meter when mixing. If peak levels exceed 0 dBFS, lower the relevant channel, insert, or Master fader.

## Save, relink, and export

- Use **File → Save** to create a `.musika` project. An asterisk marks unsaved edits. Use **Ctrl+Z** to undo and **Ctrl+Y** or **Ctrl+Shift+Z** to redo during the session.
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
