# Troubleshooting

Ten things that stop first-time users and what to do, followed by the messages the screen shows.

## Ten first-time stumbles

### Q1. The number stays as a dash
It is not measured, or no sound arrives. Play the DAW.

### Q2. PRE is not in the list
Insert PRE and then POST on the same track. Check that both versions match.

### Q3. I cannot press Start
Stop playback and recording. Follow the reason shown on screen.

### Q4. No sound while measuring
POST is muted during stopped AUTO and SIGNAL runs. It comes back when the run finishes.

### Q5. Sound does not come back after a stop
Turn the monitors down first. For “POST is muted: play for 4 s to restore”, play the DAW for a total of 4 seconds. For “POST is muted (press to restore now)”, press that notice once. Check that normal output has returned.

### Q6. I cannot find LISTEN
If it is not in the footer, check **MENU**. Select a PRE in POST first.

### Q7. I chose PRE but hear POST
POST plays while Hypha cannot confirm the timing. Keep playing.

### Q8. APP gets no sound
Play sound in that app. On Mac, check the helper app and the audio capture permission.

### Q9. LRA does not appear
LRA needs 60 seconds or more. Keep playing.

### Q10. Where is my saved result
In Documents, or in the place you chose with **Change location...**.

## Messages on screen

These messages report a state. Follow the guidance shown on screen.

| Screen | What happened | View |
|---|---|---|
| **No measured history yet** | No measured history is available. | LEVEL |
| **No measured time history** | No measured time history exists yet. | TIME |
| **No verified difference history** | No verified difference history is available. | TIME |
| **No stereo field measured** | No stereo field has been measured. | SPACE |
| **No values in the displayed range** | No value falls in the displayed range. | MEASURE |
| **No song in this set** | The selected set contains no songs. | REFERENCE |
| **MACOS BLOCKS THE FILE / ALLOW THE DAW IN SYSTEM SETTINGS** | macOS does not let the DAW read the song's file. Turn the DAW on in System Settings > Privacy & Security > Files & Folders, then press the B, C or V button you were using again. If nothing changes, reopen the DAW. If the DAW is already on, check that the disk with the song is connected and that you may read it. | REFERENCE |
| **Delay unmeasured / Check delay compensation** | The audio itself cannot confirm how PRE and POST line up in time. A held tone, one waveform repeated, or silence gives no position. Play music that changes for a few seconds, and check that no plug-in between PRE and POST adds delay without reporting it. | LISTEN and BLIND |
| **Reading unavailable** | The reading is unavailable. | TIME |
| **LUFS-S shows after 3 s of play** | LUFS-S covers the last 3 seconds. It shows after 3 seconds of continuous play from the start, a jump or the loop point. | TIME |
| **Waiting for corresponding PRE observation** | The corresponding PRE observation is not yet available. | TIME |
| **Rate unsupported. Try a 48 kHz project** | Try measuring in a separate 48 kHz project. | LEVEL |
| **No meter frame is available.** | The meter frame is unavailable. | LEVEL |
| **No history yet** | No history is available. | LEVEL |
| **No Guide received from Kirin OS. Check Guide in Kirin OS.** | Guide has not been received. | Guide |
| **No active signal.** | There is no active signal. | LEVEL |
| **Measurement stopped. Reload Hypha** | Measurement inside Hypha has stopped. Remove Hypha and insert it again, or reopen the project. | LEVEL |
| **No TP events yet** | No true-peak event has been recorded. | LEVEL |
| **History is already live** | History is already live. | LEVEL |
| **Click the history to hold a point first** | No history point is held for copying. | LEVEL |
| **No earlier TP over -1 dBTP** | There is no earlier TP event above the stated level. | LEVEL |
| **No later TP over -1 dBTP** | There is no later TP event above the stated level. | LEVEL |
| **No valid true-peak observation in this run.** | No valid true-peak observation is available for this run. Do not read a missing value as zero. | TIME |

<!-- fault-guide -->
## Error codes

Look for the code at the end of the notice. Preparation and waiting for input have no code. Click the notice strip to copy the diagnostic code alone or save it as a text file. Closing the notice does not change playback or measurement.

<!-- hypha-faults -->
| Code | What happened | What to do | How to tell it worked |
|---|---|---|---|
| HY-APP-01 | APP could not start. No new comparison. | Check playback and press APP. | The app list opens. |
| HY-APP-02 | APP timed out. Comparison stopped. | Press APP, pick the app, match levels. | APP responds to selection. |
| HY-APP-03 | The helper quit. APP comparison stopped. | After DAW output returns, press APP. | The helper opens again. |
| HY-APP-04 | APP audio unavailable. App comparison interrupted. | Check the output device and press APP. | App audio reaches POST. |
| HY-APP-05 | Helper version differs. APP is unavailable. | Reopen the DAW or reinstall Hypha. | APP opens the picker. |
| HY-APP-06 | Volume not restored. Levels may differ. | Reopen the apps and check Volume Mixer. | The app is at its original level. |
| HY-REF-01 | Audio did not load. Source unavailable. | Check the file and select it again. | The source loads. |
| HY-REF-02 | Copy failed. Source not ready. | Check free space and write access. | The copy completes on retry. |
| HY-REF-03 | Source check failed. Reference data unverified. | Publish again in Kirin OS. | The source passes verification. |
| HY-REF-04 | Unknown format. Reference not loaded. | Update Kirin OS and Hypha. | Reference sets appear. |
| HY-REF-05 | Source rejected. Reference unavailable. | Check the source in Kirin OS. | The selected source is ready. |
| HY-REF-06 | Refresh failed. List may be incomplete. | Check items in Kirin OS and refresh. | All expected items appear. |
| HY-MEAS-01 | PRE and POST versions differ. Pair blocked. | Install both together and reopen the DAW. | PRE and POST connect. |
| HY-MEAS-02 | Measurement stopped. Result incomplete. | Check PRE and POST, then start again. | A new result appears. |
| HY-MEAS-03 | Capture failed. No new comparison. | Play the range and capture again. If it stays, reload Hypha. | Both sources are ready. |
| HY-MEAS-04 | Reset failed. Old values may remain. | Check the meter and reset again. | The meter clears. |
| HY-MEAS-05 | Record check failed. Check the result. | Verify the pair and record again. | Record finishes with a result. |
| HY-MEAS-06 | Stop unconfirmed. Recording may continue. | Check each POST and stop active ones. | No POST shows Record active. |
| HY-SAVE-01 | Write failed. Save incomplete. | Check space and folder permissions. | The new file appears. |
| HY-SAVE-02 | Save unconfirmed. A file may exist. | Check the folder before retrying. | The result opens from disk. |
| HY-SAVE-03 | CSV failed. JSON saved. | Save both again under a new name. | Both files appear. |
| HY-SAVE-04 | Export failed. No new file. | Reopen the result and save again. | The export completes. |
| HY-SAVE-05 | Setting not saved. It may revert. | Check write access and set it again. | The setting survives reopening. |
| HY-SAVE-06 | Backup unconfirmed. Recovery uncertain. | Save the result in another folder, then reopen Hypha. | The new copy opens. |
| HY-SAVE-07 | File check failed. Open blocked. | Check the original or save a new copy. | The new copy opens. |
| HY-LINK-01 | Kirin OS link unconfirmed. Status unknown. | Open Kirin OS and check the result. | The item appears in Kirin OS. See OS-LINK-01. |
| HY-LINK-02 | Work link interrupted. No attachment. | Save from MENU and check Work. | The saved file opens. |
| HY-VIEW-01 | Screen settings not restored. Audio is unchanged. | Set them again, then save the project. | The setting survives reopening. |
| HY-VIEW-02 | Update check failed. Latest version unknown. | Try again later or check the downloads page. | The latest version is shown. |
| HY-VIEW-03 | Browser did not open. Page not shown. | Check the default browser or copy the official URL. | The page opens. |
| HY-MEAS-07 | CLEAR failed. Old TP and Clip may remain. | Press CLEAR again. | TP and Clip clear. |
| HY-VIEW-04 | Saved Hypha settings not read. They are not applied. | Do not save over this project. Update Hypha and reopen it. | The saved settings return. |
<!-- /hypha-faults -->

If the outcome is unknown, check for the item in Kirin OS before trying again.

If the problem persists, contact support with the code, Hypha version, DAW and last action. Omit song names and file paths.
