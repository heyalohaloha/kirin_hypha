# Start AUTO or SIGNAL with the DAW stopped

Measure what your plug-ins do to the sound without pressing play.

[日本語](measure_stopped.ja.md) · [Recorded checks by host and format](screen_and_keys.md#stopped-measurement-by-host) · [Stopped SIGNAL records](../release/1.1.60-daw-feature-evidence.md#stopped-signal-by-host)

## Your first run

1. Put PRE and then POST on a dedicated measurement track. In POST, select that PRE.
2. Stop playback and recording. Turn your monitors down.
3. In POST, open **MEASURE** and choose **AUTO**. Start with **QUICK** (about 7 minutes).
4. Watch the master meter as you press **Check −60 dBFS**. If the meter moves or you hear a sound, press **Stop** immediately. If the meter stayed still and you heard nothing, press **Start measurement** when prompted.
5. When it finishes, press **View results**. Close the list and follow the saving steps below to keep the result.

Below: AUTO, SIGNAL, SOUND and saving, in that order.

## AUTO (measure many items)

### Choose QUICK or FULL

| Plan | Items | Time | Use it when |
|---|---:|---:|---|
| QUICK | 34 | about 7 minutes | you want a fast look |
| FULL | 184 | about 30 minutes | you want more frequencies and finer steps |

Choose **QUICK** or **FULL**. If the buttons do not fit, use **MENU → AUTO duration**.

### Why a second press

- Watch the master meter as you press **Check −60 dBFS** and throughout both checks. Hypha checks −60 and −40 dBFS in order, capped at the plan’s maximum. Digital full scale is 0 dBFS.
- If the meter moves or you hear a sound, press **Stop** immediately. Check sends and monitoring.
  POST mutes its output, but another send or bus can carry the test sound to the master without Hypha detecting it.
- If prompted, press **Start measurement** only if the meter stayed still and you heard nothing during both checks.
  Hypha runs the remaining checks and the measurement automatically.

Normally you press twice. If Hypha cannot verify a single output, even a quiet plan needs two presses. One press is enough only in these cases.

- In REAPER, the selected PRE comes before a single POST on the same track and Hypha on the master confirms silence.
  The track feeds only the master, with no parallel effects, other sends, hardware outputs or folders.
- In REAPER, you repeat a completed measurement with the same routing, pair and plan.

### While it runs

POST is muted during the run. Keep playback stopped.
The screen shows the time left. Press **Stop** to stop.

### Reading the finished screen

**Measurement finished** means the run is over. The counts are measured / planned.
The values show how the sound changes between PRE and POST.
A dash or a missing item was not measured. It does not mean zero.

### If it stops early

If you can continue with the same pair, buffer and plan, **Resume** appears once output returns.
It repeats the checks from −60 dBFS, then measures what is left.
To measure from the beginning, press **QUICK** or **FULL** beside it.
**Save result** keeps what was measured.

## SIGNAL (one test sound)

Hypha sends one sound and compares what comes back, as plots and numbers. A sound has a pitch, a level and a type.

1. Open **SIGNAL** in **MEASURE**.
2. Choose a type in the left column.
3. Watch the master meter as you press **Check −60 dBFS** and throughout both checks. If the meter moves or you hear a sound, press **Stop** immediately. If prompted, press **Start measurement** only if the meter stayed still and you heard nothing.

There are two types: **Level and frequency** and **Level**. AUTO measures frequency response, time behaviour, dynamics, stereo and loudness.

When available in MENU, “Open SIGNAL setup” takes you to the settings. Choose “Stop SIGNAL measurement” to halt the test, then check that output returns.

## SOUND (compare loudness with your song)

See the level difference between PRE and POST while the song plays. No test sound is made.

1. Choose **SOUND** in **MEASURE**.
2. Play the DAW.
3. Read the current difference and the recent line.

It compares the same 400 ms of momentary loudness. Loudness is how loud it sounds to the ear.

## View results

“Show previous AUTO copy” in MENU displays an earlier result.

In POST, open **MEASURE**, select the mode you used and press **View results** when it appears in the top row. This opens the latest result for that mode. The button is hidden during A | B comparison. Return to a single graph first. If the row is too narrow to show the button, widen the Hypha window.
If you see “Result from an earlier pair”, measure the current pair before comparing.

- **SOUND** lists the seconds before the end, PRE and POST LUFS-M, POST − PRE in LU and the reason, starting with the point nearest the end. If you see “Cannot confirm the difference for the same 400 ms”, play the same passage through both plug-ins.
- **AUTO** lists each item, its value and its state or reason. If the run stopped after measuring some items, read the reason and next step below the title. Close the list and press **Resume** if offered. To start over, check that the master meter is silent and press the confirmation shown, such as **Check −60 dBFS**.
- **SIGNAL** shows the conditions, test signal and measured values. If you see only a reason in place of a value, close the list and check the test signal plan and the on-screen instructions.

Scroll down for more rows. Press **Close** at the top right or Esc to return. Opening the list does not start a measurement or save a file. To keep a file, look for **Save result** before starting another measurement.

## Saving

1. Press **Save result**.
2. Check the line that says where it saves (**Save in Documents**; for AUTO, **Saves 2 files in Documents**), then press **Save result** again. If the line says **Choose a save location**, or to save elsewhere, press **Change location...** first.

- The result file is `.hyphameasure`. Press **Open in Kirin OS** and check that Kirin OS shows the result from the same file.
- AUTO also writes a `.csv` with the same name. Open it in a spreadsheet.
- The DAW project does not contain measurement results.

If “A previous measurement is available” appears, choose “Save a copy” (Return) and select a destination. Choose “Later” (Esc) to postpone saving. “Discard backup” removes only the previous measurement kept on this device. Your saved files remain.

## Which DAWs can start

The DAWs and formats that can start a stopped measurement are listed in one place:
[Stopped measurement by host](screen_and_keys.md#stopped-measurement-by-host).

PSR now uses the highest True Peak over the same three seconds as LUFS-S, so it differs a little from 1.1.59.
LRA appears after 60 seconds or more. True Peak is an estimate and can differ by conditions and band.

---

## Detailed conditions

The rest covers troubleshooting and settings for each DAW.

Version 1.1.60 allows a stopped start in Logic Pro (AU, macOS 14.2 or later), Studio Pro (AU and VST3), REAPER (VST3), Live (VST3), Bitwig Studio (VST3) and Pro Tools (AAX, macOS 14.2 or later) on Mac, and Cubase, Studio Pro, REAPER and Sonar (VST3) and Pro Tools (AAX) on Windows. Cubase on Mac, the REAPER AU build, and Live and Bitwig Studio on Windows cannot start it. Use SOUND while playing (REAPER can start it with VST3). Stop playback and recording, then proceed only when the current PRE/POST route offers Start. Checking settings, completing a run, and saving the result are separate steps. Viewing a saved SIGNAL during playback does not start a run.

### If a quiet test signal cannot pass

| Processing on the dedicated measurement track | What to check |
|---|---|
| Noise gate, expander, mute automation | The quiet first test signal may be attenuated or removed; check the setting or bypass only the intended test processor before retrying. |
| Sleeping plug-in, delayed opening | Confirm stopped processing and the correct PRE/POST route. |
| Auto gain, sidechain, M/S, mono or swapped channels | Check the exact intended chain and its routing; do not interpret a failed path check as a result. |
| Many plug-ins or a long delay | Confirm the processing chain and reported delay; retry on the dedicated measurement track. |

Do not increase the trial amplitude or skip its quiet safety stages. The failed check does not identify the processor automatically.

Use these checks for the notice you see. A setting being correct does not mean the stopped path has been confirmed, a mode is ready to start, or a measurement is complete. The linked list is separate from this setup guide.

<a id="start"></a>
Only one stopped AUTO or SIGNAL measurement runs at a time in a DAW. If POST says **Wait for the other measurement to finish**, finish or stop the one on the other track first. Other tracks can keep their own Hypha; if one of them was silent and then hears sound while a test signal is running, the measurement stops, because the signal may have left its track.

If preparation takes a long time, POST says **Still preparing. Check selected PRE and DAW audio settings. Keep playback stopped.** This is not a diagnosis of one particular fault. Check the selected PRE and the DAW audio settings, and keep playback stopped.

### Start from POST

1. In the measurement track, place PRE before POST and select that PRE in POST. Stop playback and recording.
2. Open **POST → MEASURE**. Select **AUTO** for a series or open **SIGNAL** and use **PLAN** under **Test signal plan** to choose what to measure.
3. Keep playback stopped, watch the DAW master meter and press **Check −60 dBFS**. If the meter moves or you hear a sound, press **Stop** immediately. If **Start measurement** appears, press it only if the meter stayed still and you heard nothing.

**What saved results contain.** Measurement JSON holds the kind of measurement, the values, IDs that tell pairs apart, the time, the plug-in version and format, sample rate, buffer, and the DAW and OS names. CSV uses fixed measurement codes and the result ID, not names you typed. A pair name can still identify a project, so check it before sharing. A name shaped like a file path is not written. PNG images keep what is visible on screen; no text or EXIF metadata is added to them. Older Record files and internal working files are separate and are not meant for sharing.

**Choosing a plan does not start a run.** Pressing a grey Start control does not start a measurement. Read the displayed reason and its next step. AUTO QUICK and FULL choose a series; the SIGNAL plan selects the particular measurement.

In AUTO, follow the reason shown now. A short reason can sit by the controls; longer guidance
can appear below the controls or in the plot area when the window is small. If AUTO says **Preparing stopped measurement. Keep playback stopped and wait for Start to become available.**, wait rather than starting playback. The terrain’s level-axis labels keep a constant dBFS step when fewer labels fit.

#### AUTO plans and time left

| Standard plan | Planned items | Approximate planned time | Key difference |
|---|---:|---:|---|
| QUICK | 34 | About 7 min | A quicker check focused on frequencies near 100 Hz, 1 kHz and 8 kHz. |
| FULL | 184 | About 30 min | A wider frequency range and finer steps. THD+N, which includes harmonics and noise, is only in FULL. |

Compare the points present in both plans only when the actual frequency, input level, route, sample rate and capture conditions match; their recipe and repeat count are the same.
QUICK includes a −42 dBFS static point that FULL does not; FULL starts its standard static points at −36 dBFS. A missing point is not a zero.
Different runs use their own noise seed and may have different settling or noise; the observed spread is not a guarantee of an identical repeat.

Alias is measured with 16 tones. Hypha skips the first 0.15 s and the last 0.1 s of each tone and reads only the settled part. A FULL run can take slightly longer than 30 minutes.

These are the standard plan counts. Any extra external-route item and points added during FULL are separate. The planned time is not a finish-time guarantee. Once the run is under way, **Estimated time left** changes with the current run; **Time left: updating** means there is no usable estimate yet. A narrow window can show a shorter label or omit it. The plan or an older run does not fill in the current estimate.

THD is measured within the observed interval. With slowly varying processing, it may differ from the settled value.

#### Configurations with stopped-measurement records

| DAW | OS / format | Notes |
|---|---|---|
| Logic Pro | Mac / AU | AUTO and SIGNAL. Use an empty software instrument track. |
| Cubase | Windows / VST3 | AUTO and SIGNAL. If Hypha asks for the buffer, pick the value shown in Studio Setup. |
| Cakewalk / Sonar | Windows / VST3 | AUTO and SIGNAL. If Hypha asks for the buffer, pick the value shown in Driver Settings. |
| REAPER | Mac / VST3 | AUTO and SIGNAL. |
| REAPER | Windows / VST3 | AUTO and SIGNAL. |
| Studio Pro | Mac / AU | AUTO and SIGNAL. Before starting, use **Choose device buffer** and pick the value set in Studio Pro. |
| Studio Pro | Mac / VST3 | Same as above. |
| Studio Pro | Windows / VST3 | Same as above. |
| Pro Tools | Mac / AAX | AUTO and SIGNAL. macOS 14.2 or later. |
| Pro Tools | Windows / AAX | AUTO and SIGNAL. Pick the H/W Buffer Size shown in Playback Engine. |
| Live | Mac / VST3 | AUTO and SIGNAL. Pick the buffer value from Live's Audio settings. |
| Bitwig Studio | Mac / VST3 | AUTO and SIGNAL. Pick the Block size from Bitwig Studio. |

This list does not confirm start, finish or save for this run or for every configuration. Follow the current notice in the DAW. Do not use this list in place of an available Start control.

<a id="pair"></a>
### PRE/POST pair, or the normal output is not confirmed

Select the intended PRE in POST on the measurement track and check that both plug-ins are from the same version. If POST says **Reopen DAW: PRE/POST version mismatch**, the selected PRE is a different version from POST: quit the DAW and open it again, and if the notice stays, install Hypha again. If POST says **PRE is not running (bypassed or stopped)**, the selected PRE is bypassed or the DAW has stopped processing it: turn PRE's bypass off and wait a few seconds. If there are several matching choices, use only the intended test pair for this measurement. When the previous attempt is returning to DAW output, wait for its completion. A result from an old PRE/POST pair or measurement context is not saved as the current AUTO result. Follow the current prompt to measure again when needed. The SIGNAL start message describes the current SIGNAL state, not the previous AUTO attempt. If the menu offers **Release SIGNAL output now**, follow the instructions shown and confirm normal DAW output before recording or exporting.

<a id="transport"></a>
### Playback, recording, render or timing

Finish the current playback, recording, export or audition. Check that the measurement plug-ins are not bypassed and keep the DAW stopped. If the host position or timing is unavailable, select the measurement track again and check that stopped processing is arriving. Do not use an export or a past measurement as evidence that the current path is ready.

Measurement continues during the count-in before recording. To record, stop the measurement first.

The noise between PRE and POST, read before any test sound, can be up to −50 dBFS; anything louder cannot be measured. With tape flutter, the left, right, mid, side and aliasing items read **NOT MEASURED**.

When a run finishes, POST returns to normal output by itself. After an early stop, POST stays muted until the test signal has ended and the same route is known to be quiet. When PRE is confirmed stopped, the notice reads **POST is muted: play for 4 s to restore**: play the DAW for a total of 4 seconds and the output returns. Time spent stopped does not count.

When PRE cannot be confirmed stopped, playing alone does not restore the output: press **POST is muted (press to restore now)** once, or choose **Release SIGNAL output now** in MENU. The output fades back in over 20 ms. With long delays, parallel paths or external hardware, a late test signal can still be heard after the output returns, so lower your monitor level first. If you remove a POST that is still receiving a measurement mute, another POST added inside the same DAW process starts muted until you press **Release SIGNAL output now** once (or play for four seconds if PRE has been confirmed stopped).

A DAW that runs plug-ins in separate processes cannot carry this mute over. If 128 earlier measurements still keep an output muted, a new one cannot start: insert one new POST, lower the monitor level, choose **Release SIGNAL output now** in MENU, then wait until **Start measurement** or the displayed confirmation button is available. If a measurement is already running, press **Stop** first and follow the mute notice; no restore press is accepted while measuring. Check that the output has returned before recording or exporting.

When this host and plug-in format have no stopped-measurement record in the product, Hypha shows the following notice.

> No stopped test for this DAW/format.<br>
> Play for SOUND. For apps, try APP.

Choose **SOUND** and play the material if you want to measure playback. This does not change the device buffer or start a stopped measurement.

If the DAW stops calling the plug-ins for a second or more while POST is still muted (for example when it releases the audio driver in the background), the panel shows **DAW processing has stopped. Bring the DAW window to the front.** POST stays muted until processing returns; then use **Release SIGNAL output now** in MENU if the output does not return on its own.

After you press **Stop**, or after AUTO is interrupted, the same PRE/POST pair with the same device buffer and measurement list can continue: once the output has returned, the button reads **Resume**. The measurement does not resume automatically. Press it; Hypha checks every level again from −60 dBFS and then measures the items not yet measured. Pressing **QUICK** or **FULL** beside it drops the continuation, so the next run starts over from the first item; **Carry on** brings it back.

**Results so far can be saved.** means the measured items are also available as a file. Continuing is lost when the DAW or the project is closed, or when the pair, route, device, buffer, rate or plan changes, or the device buffer is chosen again. If you changed a plug-in or a setting between PRE and POST, measure from the start instead of continuing.

<a id="device"></a>
### Audio device, buffer, format or connection

Check the current device and its I/O buffer, the sample rate, channels and both plug-in instances. The size of a processing block is not necessarily the device buffer. A displayed processing block does not identify the device setting. If the DAW setting is unknown, leave it unconfirmed. If the DAW is changing its block size or format, wait for it to settle; keep the same route. Where the notice says the route needs macOS 14.2 or later, check **About This Mac**. An observed output buffer does not confirm either plug-in's timing.

**View results** in SOUND lists a **Processing block setting**: the processing length the DAW reports to the plug-in, which is not necessarily the device buffer.

#### Confirm the device buffer from MENU, if offered

1. Open the DAW’s audio settings and note the current **device buffer** in frames. Keep the DAW running and leave playback and recording stopped.
2. In POST, choose **MENU → Device buffer for AUTO and SIGNAL**. Follow **Choose the buffer size set in the DAW audio settings.** Choose the current value, or select **Confirm the last choice** only if it still matches. If your device uses a size that is not in the list (for example 528), the arriving size and its 2× and 4× appear at the top of the list. Choose the one the DAW shows; nothing is selected for you.
3. If you see **Could not confirm the device buffer. Keep the DAW stopped and active, then choose again.**, recheck the DAW setting. Open the menu again and choose it for the current setup.

Nothing is selected for you. The line above the list names the DAW setting to copy, for example **Choose the H/W Buffer Size set in Pro Tools.** If the value you choose cannot produce that length (you choose 441 while blocks of 480 arrive), Hypha asks once: **Arriving 480. DAW says 441? Choose 441 again.** Check the DAW setting and choose accordingly.

Some DAWs deliver a larger block while stopped than the device buffer: Pro Tools on Windows delivers 1024, and Studio Pro on Mac can deliver 2048. There, a value that divides the arriving size is accepted the first time, and the line at the bottom may say **Audio arrives in 1024 now.** (or 2048). Still choose the value the DAW settings show, not the arriving size.

The menu is shown only when the current host and plug-in format need this step
and its stopped setup can be confirmed. If there is no menu, follow the
current notice rather than choosing a callback size or starting playback.
Confirming the setting does not start or qualify a measurement. Do not use
a saved setting as evidence that the current PRE and POST are ready.

<a id="plan"></a>
### SIGNAL test signal plan

Under **Test signal plan**, use **PLAN** to choose what to measure, rather than opening a saved
result. Choosing the plan does not start the measurement. If the plan no longer matches the current audio format, choose it again. If **LEVEL × FREQ** asks for whole cycles, try 1000 Hz for 1 second. If the **LEVEL** duration is off its 0.1-second grid, start with 0.4 seconds. Wait for the current control rather than repeating an old confirmation.

**MENU → Start SIGNAL measurement** can show the current step instead, such as **Check −60 dBFS** or **Start measurement**. If it cannot start, the item shows what to check next. If it says **Select the measurement plan again**, choose a plan instead of reopening a saved result. If the input or conditions change and the run is not accepted, follow the current notice and leave playback stopped until the next confirmation is available. **Measurement interrupted. Check PRE and POST before measuring again.** describes an interrupted run, not one that is still waiting to start.

#### Short messages in the AUTO panel
- **Choose PRE again**: select the intended PRE in POST on the current measurement track. **Check PRE and POST**: check the two inserts first.
- **Check empty instrument track**: use Logic's empty software instrument track, not Stereo Out. **Check Logic audio output**: check the DAW output without starting playback.
- **Wait for Start**, **Wait for render to end** and **Wait for audio to end** are different states; wait for the stated condition before pressing Start. **Stop recording; check bypass** and **Check rate and channels** point to separate settings.
- **Use a new PRE instance** or **Use a new POST instance**: replace the indicated duplicate instance on the measurement track, then check the pair again.

#### Stop a measurement before changing the setup

Use **STOP** and wait for the test signal to end before playback, a format change, or bypass.
Closing the editor is not a confirmation that the signal has ended. Reopen MEASURE and check
the current state; an interrupted run is not a complete saved result.

#### After SIGNAL starts

The plan shows the intended sound steps, playback levels in dBFS and duration in seconds, not a
measurement already taken. Waiting for the body is not completion. If the run stops or shows a
partial result, keep playback stopped and check the displayed reason before making a fresh
confirmation. An earlier displayed result is not a new measurement. When **Save result** is
available, save the current SIGNAL result as a `.hyphameasure` file. This covers LEVEL × FREQ, LEVEL
and re-runs of AUTO list conditions that have a value; it is not offered without a value, or for
STEP and BURST, whose sound the current file format cannot describe. **Open in Kirin OS**
sends a request; check the result in Kirin OS itself before treating it as opened.
When the distortion (THD) is within 6 dB of the test tone’s own floor, Hypha shows only the bound,
such as “≤ −152.6 dB (limit)”, not a measured value, and the file marks it below floor without a number. This mark is not a measured value of 0 dB. The DAW delivers 32-bit audio. Rounding in that audio can shift distortion components below −115 dBc by more than 0.1 dB.

Saving AUTO writes the measurement result (.hyphameasure) and a CSV with the same base name.
Open the measurement result, not the CSV, in Kirin OS. A blank CSV value means not measured, not zero. Matching the CSV to its source file does not confirm that the result was opened in Lens. A saved result that reached the end can still have gaps; that status does not describe the DAW transport.
The measurement result records the measurement time, DAW, one pair name and the separate PRE and POST instance IDs, not their individual display names.

#### When AUTO stops before completing

The narrow AUTO panel names the stop category; point at the start (or Resume) button to see the full reason and next action. Related internal causes share a category (audio gap, timing, silence, setup, route or signal return). A prior output mute has its own category and follows the new POST procedure above. When the cause cannot be identified, follow the current notice rather than guessing a setting. A user-initiated Stop is not an unexplained failure. Press Resume only when enabled. A saved partial result retains the original cause code when available.

See [progress, interruption and saved history](auto_progress.md#auto-progress-en) to tell a current estimate from previous results.

**Run interrupted** (or **Partial** in a narrow window) shows the points recorded in that run. When **Save result** is available, save those points before starting a new run. The save option is not a confirmation that a file was written; check Hypha’s local save notice.

When a current AUTO result offers **Keep this AUTO result as A** in the POST menu, it keeps a read-only comparison A in this window; it does not save a result or start measurement. With a different current run on the same settled PRE/POST pair, **Compare AUTO results** is offered. If the conditions no longer match, there is no comparable result. This is separate from opening a previous backup.

A saved partial result is for review in Lens. Opening it does not resume AUTO. Return to **Hypha → MEASURE → AUTO** to check the current PRE and POST and start a new measurement when offered. An older file is not evidence that the current run measured or saved anything. **Measurement finished** with **Gaps** means the run reached the end but some points were not measured; it is different from a run that stopped early.

About **Resume**: a switch between QUICK and FULL ends the offer to continue. So that a setting changed while stopped is not mixed into one value or line, these groups start again from their first item when the stop cut them (the list is measured in order, so later items are measured again too): every LEVEL x FREQ point; the static curve with ATTACK/RELEASE; the silent floor with THD+N. NOISE FLOOR is the unweighted RMS from 20 Hz to 20 kHz. The PRE to POST time is the one read in the trial that finished Pink.

PINK reads 31 frequencies. See the SWEEP curve for narrow peaks and dips between them. At 44.1 to 192 kHz, SWEEP also reads six frequencies near the top of its range. Saved results keep them (`response_added` in a SIGNAL result; `added_curves` in AUTO JSON and `plot_added` rows in AUTO CSV), and the graph draws only those inside its 20 Hz to 20 kHz scale. If the first step, read around 1 kHz, finds that PRE to POST changed by more than 0.1 dB, Hypha shows **Settings changed. Measuring from the start.** and begins at the first item.

On a stereo track, the AUTO graph and "Level and frequency" in SIGNAL measure the left channel. "Level" in SIGNAL (LUFS-M) is the value for both channels together. On a card, **L** is left, **R** is right, **L/R max** is the larger of the two and **L+R** is both together. For differences between the sides, read the STEREO card in AUTO. In AUTO, when the separate left and right sweeps do not agree, or could not be compared, the result sentence starts with "Left (L):". "Level and frequency" in SIGNAL does not measure the right channel, so its result always starts that way. That sentence says nothing about the right channel. What AUTO reads at several input levels ("at every level measured" and the compressor graph) is always the left channel.

### Windows VST3: what to record when a check fails

If Start is unavailable for stopped SIGNAL (for example in Studio Pro), do not start playback to run SIGNAL. To measure music, choose **POST → MEASURE → SOUND** and play the track normally. SOUND compares the same 400 ms through PRE and POST. It is not the SIGNAL test.

Record the DAW and the loaded PRE and POST plug-in versions before changing settings.
A visible editor, a device buffer shown by the DAW, and fresh stopped callbacks are different
observations. For a save problem, record the exact selected destination and whether Hypha
reported a local save. If the result is not displayed later, reopen that same file in Lens.
Do not infer a Windows timer or shared-memory fault merely because a meter was not updated.

For other features and their evidence scope, see the [host and feature index](host_feature_index.md).

<a id="logic"></a>
### Logic Pro (AU)

Stopped SIGNAL is available for AU on Mac. The earlier check does not show a newly completed or saved run on this build.

Use one empty **software instrument** track with PRE then POST; do not use Stereo Out for this stopped check. If the silence check finds a signal, stop MIDI or other input on that track. For a duplicate instance notice, use a fresh instance on the intended track and select it in POST. If the output buffer is unverified, check the project's audio device and leave playback stopped.

A prompt to confirm signal level is a step, not a completed AUTO result. If AUTO goes back to waiting, read the new reason. After changing the PRE/POST pair, changing audio format or reopening the project, confirm that the result belongs to the active pair before choosing Save. A result from the previous pair is not a new measurement.

#### When stopped processing is not confirmed

In REAPER, first read **Preferences → Audio → Playback → Run FX when stopped**.
The option for closing the audio device when REAPER is inactive is separate. In Studio Pro,
read **Audio Setup → Audio Device** and **Processing** separately. In Pro Tools, read the
hardware buffer and **Dynamic Plugin Processing** (shown as **Dynamic Plug-In Processing** in older versions) in **Setup → Playback Engine**.
None of these settings confirms that both plug-ins have received the current stopped audio.
If the current route is not ready, select **SOUND** for a measurement during normal playback.

<a id="reaper"></a>
### REAPER

Whether Start is offered for your format is listed in [Stopped measurement by host](screen_and_keys.md#stopped-measurement-by-host). To compare a song before and after processing, choose **MEASURE → SOUND** on POST and play the same audio through PRE and POST.

- **REAPER format not confirmed** is specific to stopped AUTO and SIGNAL. Check that PRE and POST use the same plug-in format in the current project and leave playback and recording stopped. Matching formats alone do not establish that a run can start. SOUND with ordinary playback is a separate measurement.
- If stopped processing is missing, keep REAPER in front. While another app is in front, REAPER can close its audio device (it shows "audio device closed" at the top right). Then open **Preferences → Audio → Playback** and check **Run FX when stopped**. Leave playback stopped.
- If the device is unverified, check **Audio → Device** and close Preferences before trying again. A master route, a track routed directly to the master, and a track routed through a parent folder are different paths. If the intended routing is unclear, use a dedicated stereo measurement track and confirm where its signal goes. An anticipative FX setting is not evidence of matched timing.

If the normal REAPER project has PRE and POST on different tracks, timing for one track is not proof for the other. Confirm the active PRE/POST pair and current routing; if timing stays unverified, a new stopped result has not been established. Keep the current status separate from SOUND playback or an older saved result.

REAPER on Windows (VST3) can also start AUTO and SIGNAL while stopped. Anticipative FX and record arming describe the current setup, not the result. If Start is unavailable, do not play audio to start AUTO or SIGNAL. Use **POST → MEASURE → SOUND** when you want to measure ordinary playback instead.

<a id="cubase"></a>
### Cubase

Stopped AUTO and SIGNAL can be started with Windows VST3. Mac VST3 cannot start them. To compare a song before and after processing, play it in **MEASURE → SOUND**.

- If stopped processing is missing, turn on **Monitor** on the measurement track. If it stays missing, check **Settings → Plug-ins → Advanced → Suspend VST 3 Plug-in Processing When no Audio Signals are Received** and, if it is on, turn it off for the stopped measurement.
- If timing or the device buffer is unverified, close Audio Mixdown if open, check the same PRE/POST path, or check the audio driver buffer in **Studio Setup**, as the notice asks. A processing block, Mac output buffer, or **ASIO-Guard** setting does not establish matched PRE/POST timing.

<a id="studio"></a>
<a id="studio-pro"></a>
### Studio Pro / Studio One

Stopped AUTO and SIGNAL can be started with Mac AU and VST3 and with Windows VST3. Before starting, use **MENU → Device buffer for AUTO and SIGNAL** and pick the value set in Studio Pro; Start is not offered until you do. You can also use **Choose device buffer** when it appears. If Start is still unavailable, compare the song with **MEASURE → SOUND** during playback.

For a device-buffer notice, open **Audio Setup** and check **Device Buffer Size** (Studio One: **Device Block Size**). **Dropout Protection** does not give the device-buffer value. If stopped processing is missing, check that both plug-ins are active in the usual monitoring path and keep Studio Pro in front on Windows. Wait for the state shown by Hypha.

On Mac, **Mac output buffer verified** only confirms the output buffer. It does not confirm Studio Pro's processing size or that PRE and POST receive audio while stopped. Check the device-buffer setting separately, then follow the current notice for the same PRE and POST. If Start is still unavailable, that is not a completed measurement. Use SOUND for a playback measurement when appropriate.

In Studio Pro on Windows, a visible device-buffer value or a POST signal does not establish that PRE and POST processed the same stopped interval. Before starting a new run, an unavailable Start control means the new run has not begun. To measure ordinary playback instead, use **POST → MEASURE → SOUND**.

<a id="sonar"></a>
### Sonar / Cakewalk

Stopped AUTO and SIGNAL can be started with Windows VST3. Check the current PRE/POST pair and I/O buffer; use Start only if Hypha offers it.

- **Check Audio Engine and FX** means stopped processing is missing. Check **Audio Engine** and **Playback and Recording → Always Stream Audio Through FX**. Leave playback stopped.
- **Open Driver Settings** is the short I/O buffer notice in both AUTO and SIGNAL. Open **Preferences → Audio → Driver Settings** in the DAW and check the buffer. Hypha does not open or change those settings for you. SIGNAL shows **I/O buffer unverified**. Seeing stopped processing arrive does not confirm the buffer.

<a id="pro-tools"></a>
### Pro Tools (AAX)

Whether Start is offered for AAX is listed in [Stopped measurement by host](screen_and_keys.md#stopped-measurement-by-host). If the normal PRE-to-POST route plays normally, choose **MEASURE → SOUND** on POST and play the audio.

Check the output device and **H/W Buffer Size** in **Playback Engine** if the buffer is unverified. If you see **Open Playback Engine**, stopped processing is still a separate check. If processing is missing, turn off **Dynamic Plugin Processing** in **Setup → Playback Engine**. If stopped audio still does not arrive, check whether the measurement track is frozen. If recording, bouncing or bypass is active, end that operation or check bypass before a new attempt. Wait for normal DAW output and confirm that the screen is ready before starting again.

#### The AUTO run and its files

**Measurement finished** means the run ended; the count shows measured versus planned items. A finished run can still have unread items. When the display can distinguish them, **Items with nothing to measure** applies only to a subject confirmed missing for that item and trial. If a reason is unknown or the current result cannot be read, it remains in **Unread items**. The PRE to POST time is separate: if the display reports too few readings, it could not be read; this does not identify a device fault. Check the current setup and the PRE to POST time row of any separate result you choose to verify.

A saved interrupted result is not a completed run or a resume offer. The result on screen does not by itself start a new run. Use the next measurement's button only when it is available.

When AUTO is available, watch the master meter as you press **Check −60 dBFS**. If **Start measurement** appears, press it only if the meter stayed still and you heard nothing. A prompt to check the signal is not a finished result. If AUTO returns to waiting, read the message and check whether the original result is still shown before trying again.

Open the saved `.hyphameasure` in **Lens → Hypha → Open MEASURE result**. The AUTO CSV is a separate spreadsheet file. Import it with comma-separated columns and a decimal point even if your system uses a decimal comma. In the CSV/JSON, spread is the observed maximum minus minimum where a repeat range is supplied, not a standard deviation or an interval guaranteed to contain the true value. A blank spread means no such width is supplied; the low/high or reason fields describe other states, including different conditioning histories. The SYNC card shows the observed range of three returns in samples (not ±). If only the CSV failed to save, the saved JSON result is still the file to open in Lens. The final AUTO CSV column, channel, identifies the measured axis (L, R, MONO, MID, SIDE, LR_SUM, LR_MAX, L-R or M-S); blank means no measured channel or that the axis was not established.

For a HISTORY result, CSV `value` stays empty, `delta` is the signed gain after loud material minus the gain after silence (dB), and `spread` is the maximum minus the minimum of all six observations under the two conditions. For STABLE, spread is the maximum minus the minimum of the three observations after silence.

See [Ableton Live: checking a stopped result](ableton_measurement_status.md) for the visible wait reasons; this is not a verified start method.

See [Bitwig Studio: checking a stopped result](bitwig_measurement_status.md) for the visible wait reasons; this is not a verified start method.
