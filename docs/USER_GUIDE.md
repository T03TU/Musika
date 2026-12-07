# Musika user guide

## Set up sound and load samples

1. Open **Audio Settings** and choose your Windows output device. Enable both output channels for stereo playback.
2. In the **Browser**, click **+ Folder** and choose a folder containing samples. Musika searches its subfolders. Use the search box to filter by filename. Added folders are remembered in the local Musika settings.
3. Select a sample to preview it. Click **Add to Rack** to make it a channel. Repeat for a drum sample and a pitched sample. Short WAV files work well for a first project. The standard build also decodes AIFF, FLAC, and Ogg Vorbis. A sampler channel loads up to 8 million frames per file.

## Program a beat and melody

1. Select **Channel Rack** and set the tempo in **BPM**. Each row has 16 sixteenth-note steps. Click steps 1, 5, 9, and 13 on a kick row for a four-on-the-floor beat. Click a lit step again to turn it off.
2. Select **Pattern mode** on the transport and press **Play**. The active pattern loops. **Pause** holds the playhead. **Stop** returns it to the start.
3. Select a pitched channel from the channel picker and open **Piano Roll**. The original sample plays at C4. Click to add a note, drag its right edge to resize, or right-click a note to erase it. The editor snaps to sixteenth notes. Scroll vertically to reach other pitches.
4. Use **New Pattern** to start another sequence with the same channels or **Duplicate** to start from a copy. Use **Rename** to label each pattern and the pattern picker to switch between them.

## Arrange and mix

1. Open **Playlist**, select a pattern, and click a bar cell to place it. The grid has six lanes and 16 bars. Scroll horizontally to see later bars. Click with a different active pattern to replace a cell or right-click to clear it.
2. Layer patterns by placing them in different lanes at the same bar. Each clip follows changes to its source pattern.
3. Switch to **Song mode** and press **Play**. Playback starts at bar 1 and stops after the final occupied bar.
4. Choose a channel in the channel picker and set its **Gain**, **Pan**, **Mute**, and routing destination. Open **Mixer** to adjust **Master** and the four inserts. Each insert feeds Master. Gain is linear, with 1.00 representing unity. Pan runs from −1.00 for left to +1.00 for right. If the Master meter turns red, lower channel, insert, or Master gain.

## Save, reopen, and relink

- Use **File → Save** or **Save As** to create a `.musika` project. An asterisk next to the project name marks changes waiting to be saved. **File → Open** reopens the project.
- Keep the sample files with your project. For a portable project, put the samples in a subfolder beside the project file before importing them, then copy the entire folder when moving the project. Files outside that folder are remembered by absolute path.
- If a sample was moved, Musika marks its channel **Missing sample** and preserves the sequence. Select that channel, click **Relink**, and choose the audio file. Save again to store the new reference. Legacy 0.1.0 projects contain sequence data for their channels and can be assigned samples the same way.

## Troubleshooting

| If you see or hear | Check |
| --- | --- |
| Browser preview plays but the song is silent | Confirm the sample was added to the rack, steps or notes exist, and Song mode has Playlist clips. |
| An insert meter moves but the output is silent | Check Master gain, Master mute, and the selected audio output device. |
| A channel is marked **Missing sample** | Relink its media from the channel toolbar. |
| A file previews poorly or fails to import | Try converting the source to a short PCM WAV file. |
