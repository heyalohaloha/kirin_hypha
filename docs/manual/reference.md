# Reference from Kirin OS

With a Kirin OS license, POST compares your mix (A) with Reference songs (B), a Check (C) and
another Version of the same song (V), heard one at a time at matched level. This page also covers
measured targets, Version Blind, the Reference pages and level approval.

[Back to the README](../../README.md#the-full-manual)

Kirin OS automatically publishes its saved Reference library to POST; there is nothing to
connect. A small OS indicator reports the connection; received settings remain visible when media is unavailable. Hypha does not substitute
its own Factory library. POST tells Kirin OS which library it has read and which items it left out.

![Reference B: the last 10 seconds of your mix (A) beside a ranked set of four reference songs, with level match and spectral balance](../media/readme/ref_b.jpg)

Reference has four roles, each with its own button in the same place at every size: **A B C V**.

- **A — LIVE**: the original DAW input. Audible comparisons use audition copies and do not
  change the original file, the measurements or Record. The separate **LOWER A** action changes
  only the monitored level when you approve it.
- **B — REF**: Reference songs from Kirin OS. Rank up to three Reference sets for Hypha in Kirin OS;
  choose the set and the song on the B page. A song plays its Cue as Kirin OS set it and repeats it: the
  Cue's head is placed at the DAW position where you chose the song, B moves with the DAW from there, and at
  the Cue's end it continues from the Cue's head. Pressing B inside that repeating Cue joins it where it is, so
  B can start in the middle of the Cue. When you press B, or B returns after a stop or seek, at a point
  outside it (before where you chose the song, or past one Cue length when Kirin OS did not mark the Cue as a
  loop), B places the Cue's head at the current position instead of refusing. If a chosen song leaves
  the Reference set, Hypha says so instead of switching to another song. If Hypha cannot read a
  Reference set (for example from a newer Kirin OS), the B page asks to update Kirin OS and Hypha; the sets it can read
  stay usable, and while Kirin OS is publishing new sets the current ones stay.
- **C — CHECK**: a Check from a CHECK set (also ranked in Kirin OS, up to three). A Check names what
  to listen for; its songs are the CHECK set's, or the first-ranked Reference set's when the CHECK set
  has none (Kirin OS chooses them). The Cue is the section C plays.
  C compares A with the song, Cue and frequency bands chosen in Kirin OS. Measured targets are handled on B, not C.
- **V — VERSION**: another Version of the same song, aligned to A's position by its content.

**Change notes in V.** When Kirin OS includes change notes with the selected Version, V shows numbered marks at their positions in the source file. Open a mark or the note list to read its plain text; completed notes appear more quietly in the list. These times belong to that source file, not the DAW timeline. Reading a note does not seek, change the playing role or level, or apply an alignment. Notes are hidden during Blind. If the optional notes are missing or cannot be read safely, V remains usable without them.

The Hybrid VU's LU face reads loudness against the song chosen here: the song's loudness is its 0,
the chosen set's songs give a band, and in FOLLOW A the song at A's position is a needle
([Watch: the LU face](watch.md#the-lu-face-loudness-against-a-reference-song)).

**LOOP and FOLLOW A.** B and C play in one of two ways, chosen with **LOOP** and **FOLLOW A** on the B and C
pages; one choice serves both, and the project remembers it.

- **LOOP** (the default): B and C repeat a section chosen in Kirin OS (the Cue), as described above; they do
  not follow A's position in the song. The status line names the section that plays, for example
  **B CHORUS 2:53-3:07 LOOP**, and then how its level is held, for example **LEVEL FOLLOWS A (LAST 10 s)**. To
  hear another section, change the Cue in Kirin OS.
- **FOLLOW A**: B and C play the whole reference song from A's position in the DAW, so pressing A, B and C
  switches the sound at the same position, through seeks, stops and loops. The status line says
  **B FOLLOWS A**. The offset moves the song against A when it does not line up: **+** and **-** move it by
  0.1 s (with Shift, 0.01 s; hold to repeat), and pressing the amount returns it to 0. A positive amount plays
  the song ahead of A. The offset returns to 0 when the song changes or when you press another role.
  The level is matched once, when you press B or C: the whole song's Integrated loudness from Kirin OS
  against A over its ALL window (up to the last 10 minutes), and then held (it does not follow A). The
  status line says **WHOLE SONG MATCHED TO A (ALL), FIXED**. The ceiling, the shortfall at the peak limit
  and LOWER A work as in LOOP. Before a press, B's list shows the MATCH gain only for the chosen song,
  whose whole-song value has arrived; C's readout uses the whole song too.
  When A's position with the offset is outside the song, A plays and the status line says why, for example
  **B PAST SONG END, A PLAYING / MOVE A BACK OR CHOOSE LOOP**; a role that was playing comes back by itself
  when A is inside the song again. Pressing B or C there is remembered: A keeps playing, the status line says
  what the press waits for (**Playhead past the end of B's song; move it back to play**), and B or C starts
  by itself once A's position enters the song, matched with A's level at the press. Pressing A or another role, or leaving REF, cancels it, as
  with any waiting press.

Switching while B or C plays moves it to the new position with a short crossfade (A plays for the moment the
new position takes to load); the new position and its level, matched again by the new way's rule, arrive
together, so the ceiling is never exceeded. If the level cannot be matched yet (A's level is unknown), A plays,
the status line says what B or C waits for, and it starts once it can be matched. A level held while the DAW is
stopped is not reused after a switch: B or C is matched again when it comes back. Choosing or restoring a
way never starts a role. V always follows A's position by its content, and Blind is unchanged.
  V works best with Hypha on the 2Mix.

**Measured targets.** On B, drop a file onto the Reference page to measure its whole length on a worker, including files
longer than ten minutes. The current comparison keeps showing during analysis; CANCEL discards the
pending import. MAKE TARGET copies the current A display window once it contains at least three
seconds. Open DETAILS for MAKE TARGET, the target selector and removal. At 100%, DETAILS also shows the target count and playback controls; drop audio anywhere on the B page. At larger sizes B shows the drop hint and count. In B's list, select a target to compare its median spectrum with A in ONE. It has no audio: pressing B explains this and leaves A playing. After import or MAKE TARGET, B switches to ALL and immediately shows the new targets without changing the sound. A target being measured appears as a pending row. The project stores up to sixteen targets in the order added: 64-band p10, median and p90,
four-band Balance, Integrated loudness, maximum True Peak, name, duration and channel count. If the list is full, Hypha queues the remaining files in drop order. MAKE TARGET holds the measurements from the moment you pressed it. Select a target you no longer need and press the minus button. The next request fills the free place automatically. CANCEL clears pending requests and keeps the targets already added. The queue is not saved in the project. Hypha 1.1.55 and 1.1.56 kept up to eight: they read the first eight of a project with more,
and saving the project there keeps only those eight.
Comparisons normalize the loudness channel sum to A's layout; the original measurements stay intact.
The saved A window starts with fresh K-weighting state, matching a file of that window. Audio and source paths
are not stored, and no target is written into Kirin OS. The Kirin OS license is required; its library
registration and measurement preparation are unnecessary for these targets. Remove a selected target
with the minus button.
Targets saved by an earlier version while C was selected remain available in B's list when the project is reopened. When the list is full, playing A longer does not make room. If you choose to remove a target, you remove its comparison data, not the original audio file. If measurement cannot finish, follow the suggested next step; a target already on the page is not a result for the new file.

Only one role sounds at a time. The A/B/C/V buttons change the sound; pages within Reference change only the
display. When you leave REFERENCE, B, C and V fade back to A. Their selections remain, but
pending playback is canceled. Reopening REFERENCE does not restart them. APP behaves differently:
if you are listening to the app, it keeps playing. During the first match, the ring
pauses until you return. Blind keeps its existing exit behavior. Choosing a different
Check, Cue or Version changes only that role: if it was playing, it fades to A and plays the new choice with a new
MATCH as soon as it is ready; the other roles keep playing. Choosing a different B song keeps the current song
playing while the new one prepares, then crosses directly to it with its own MATCH, without passing through A.
The pressed row is selected at once and PLAYING moves when the new song is actually heard. While the B page is
open, Hypha checks the listed songs ahead of a press, up to 8 songs and 1 GB. If a song cannot be prepared or
matched, the current song keeps playing and the status line says why; the choice completes by itself when it can.
Receiving or restoring settings never starts a role.

**If you stop the DAW while using B, C or V.** If a selected role is waiting and the line says
**DAW STOPPED / PLAY DAW**, resume the DAW first; do not choose the source again just because it is waiting.
**WAITING FOR POST / CHECK PLAYBACK** is not confirmation that the DAW is stopped.
Check POST and the current playback. A remembered or queued choice is not proof that the comparison
is audible. Leaving REFERENCE cancels pending playback; after returning, choose the role's button to
play the retained selection. For the separate PRE/POST [LISTEN](live_compare.md#listen-in-one-pass)
session, use its own next step, not the APP chooser.

If you have Kirin OS and see the access panel, choose “ALREADY OWN IT?” for connection help, then “RECHECK LICENSE”. Choose “BACK” to return. “ABOUT KIRIN OS” also offers “Get a referral code (English)” and “Copy official URL (English)”.

## Compare your mix with another app

Selection, received audio, and matched level are distinct screen states.

[日本語のAPP操作手順](reference.ja.md)

Use POST on your full mix in **2MIX**. APP needs macOS 14.2 or later, or Windows 11. On an
older system, when APP cannot start or get audio from the app, Hypha names the OS it needs.
1. Open **REFERENCE** (or **REF** in a narrow window) in POST after selecting **2MIX**. When REFERENCE and APP are shown together, use the APP side to compare DAW and app audio.
2. Click **Choose an app** on the APP side (**Choose APP** in a narrow window) and choose the app. Its name confirms the selection, not audio.
3. The comparison starts by itself after you choose the app. If **App selected. Press the app button to start comparing.** appears instead, press that APP-side button. Play your mix and the other app and check input on both sides. If **▶** or **Waiting for input** is shown, resume playback on the indicated side. Protected audio is not compared.
4. Allow about 10 seconds per side of valid measurement intervals; time waiting for input does not count. A full ring means matching is ready, not that the app is already audible. **Checking [app] output** means Hypha is confirming output; **Listening to [app]** means that output was confirmed. Listen to each side to check its actual output.
5. Use **DAW** and the APP side to switch without matching again. To match the same app again, use **Compare menu → Match levels** when enabled. Leaving REFERENCE keeps the app playing. After about a second of app silence, **▶** may return without resetting the match.
6. To end the comparison, use **Compare menu → End comparison (return to DAW)**. Check that normal DAW output really returned; the **DAW** button switches the listening side and does not end the comparison.

Hypha raises or lowers the app in the comparison to match your mix, keeping its true peak at or below −1 dBTP. A completed current match can show the signed change applied to the selected app, such as **Level matched: +3.2 dB**. Peak limiting and output volume settings can change how loud you actually hear it. **Still 1.4 dB short** means the app remains quieter at the allowed level, not that a full match succeeded. These are from the completed listening comparison (10 seconds of accepted input per side), not a release target or a live output meter. A label marked **Last match** is not a new measurement or confirmation of the current output.

**Loud parts reduced by X.X dB** reports a verified three-second peak-reduction window, separately from the accepted match gain and initial shortfall. The shortfall refers to the level at the time of the match. No peak-reduction badge is shown before the window is valid, at 0.5 dB or less, or for isolated peaks. An existing badge is held as the previous value for three seconds after reduction falls to 0.5 dB or less. For example, it may read **Previous peak reduction: 1.2 dB**. If the reduction is more than 3 dB, lower the app volume, then match levels again. Stopped DAW playback or missing current input clears the current reduction display.
An orange dot beside **APP** marks the verified or briefly held peak-reduction badge; it does not change to a stronger color at 3 dB. An unverified amount and small changes do not change the dot.
After the first match, Hypha keeps measuring the overall level difference and adjusts gradually, up to 6 dB per second upward and 24 dB per second downward. Hypha preserves the dynamics of the music. If the last 10 seconds of app audio are at least 5 LU louder than the app’s overall level, Hypha limits the increase. Playback continues even if measurement falls behind.

A separate safeguard checks the last three seconds against the matched target. Above +10 LU, Hypha reduces only the excess. It also catches sudden peaks without stopping playback, then restores the level gradually.

Once an app is selected and the comparison is active, **Compare menu** can open choices even
before the first match. It is not the initial app picker. At narrow widths, look for the down arrow.

If matching pauses for DAW input, play the DAW. When audio reaches Hypha, press the app button named in the message to restart matching. On Mac or Windows, if you change the app’s playback volume, normalization, EQ or spatial audio,
open **Compare menu → Match levels** when enabled. This starts a fresh measurement for the same app without opening the picker. Opening the menu alone does not start it. The match compares
audio received by Hypha, not the app's volume setting or streaming loudness target.

On Windows, if you change the app’s volume yourself, Hypha can show **App volume changed**
and the status message **Match levels again** (not an extra button). If the app is being heard and direct playback is confirmed, it
shows **App sound is also playing directly** instead. If **Match levels** is enabled, use it to remeasure the same app. If it is disabled, check that both sources are playing and retry from the current comparison.
Do not read either notice as the normal **Matched** state.

During the first match you hear the DAW. Click **DAW** to cancel, then select the APP side to start again.

When you match again, the current source keeps playing at its present level. While you listen to the app, **Listening to [app]** stays on screen. Only the level row shows progress, such as **Matching 37%**. On Windows, volume changes do not replace that progress message. Click **DAW** to cancel the new measurement and hear the DAW. The previous match remains available.
Switching to **TRACK** returns you to the DAW. Back in **2MIX**, explicitly select the APP side
again to listen. Returning to 2MIX is not itself confirmation that the app is playing.
While you listen to the app, a dropout leaves a silent gap. Hypha does not switch to DAW audio during that gap. The app resumes when fresh audio arrives. To hear the DAW sooner, press **DAW** or end the comparison.
Canceling **Choose another app** (on Mac, also closing the chooser or leaving it open for five minutes) keeps the current comparison and level match if it is still active; the source changes only after you choose an app in the list. This applies on Mac while levels are being matched or the comparison is playing, and on Windows after a completed level match.
Use **Compare menu → Choose another app** to replace a source, or **Compare menu → End comparison (return to DAW)**
to finish. The **DAW** side alone does not finish the comparison. During the return, **Waiting for DAW output**
or **Ending comparison.** may appear. Hypha also returns to the DAW if the app closes, permission
is denied or its audio is protected. If you see **!**, hover over it for details. When the lower-right button changes to **Close**, press it to dismiss the end notice.

<a id="app-platforms"></a>
### Mac and Windows: different notices

| What to check | Mac | Windows |
|---|---|---|
| First use | macOS 14.2 or later. APP ordinarily uses an audio helper. Read a macOS prompt if one appears; do not proceed with APP comparison if you do not allow it. | Windows 11. Follow the available APP prompt and play the selected app on this computer. Mac helper instructions do not apply. |
| Canceling a different app selection | The current selection is kept when comparison is still active. | The current selection is kept after the first match has completed, while comparison is still active. |
| Output changes | If **The Mac output device changed.** is shown, wait for normal DAW audio before choosing again. | If **Windows audio output disconnected.** is shown, first confirm that the selected app is playing on this computer. |

When Kirin OS Reference content is available, the APP chooser need not cover the Reference view. If the Reference library is not available, APP can still compare local app audio in POST 2MIX when the screen offers it. APP is not a Kirin OS song picker, save or recording action.

**If APP comparison stops unexpectedly**

| What the panel shows | What to do next |
| --- | --- |
| Just after ending: **Waiting for DAW output** or **Ending comparison.** | Wait for the DAW's normal output to actually return. The message does not mean it has returned; do not choose the app again yet. |
| **The selected app closed.** | Once the DAW has returned, reopen the app before choosing it again in **APP**. |
| **The Mac output device changed.** / **Windows audio output disconnected.** | For the Mac message, use **APP** to choose again once the DAW has returned. For the Windows message, check where the app is playing first. |
| The DAW restarted audio processing, or a comparison timed out | Follow the next step shown. If it still says to wait for DAW output, do that first. A timeout does not identify what caused it. |
| **No eligible app was listed.** | Open the app on this computer and press **APP** again. This is different from an app list that did not load. |
| Comparison ended without a more specific reason | Do not assume why it ended. If normal DAW audio is back and **APP** is available, choose the app again. |


**Additional APP notices** (these do not establish that output has returned):

| Notice or condition | Next step after normal DAW output has returned |
| --- | --- |
| Capture permission denied | If you choose not to allow the audio capture, end the comparison and continue with the DAW. Only the authorised user decides whether to allow the OS request. |
| APP helper and POST versions differ (Mac) | The screen says “Reopen the DAW. If this stays, install Hypha again.” If the DAW was open while Hypha was installed, reopening it is enough. If the message stays, save the project, close the DAW normally and use the appropriate official Hypha installer for the intended version. Follow the installer prompts yourself; do not replace the helper manually. |
| App volumes not restored (Windows) | Too many lowered apps are still waiting for their volume. Open those apps once so it returns, or raise them in Windows Volume Mixer, then press APP. |
| App volumes differ (Windows) | The app plays at two different volumes, so the comparison ended and you hear the DAW. Set both to the same level in Windows Volume Mixer, then press APP. |
| Audio helper exited (Mac) | When normal DAW output has returned, select the app again if APP is offered. A quit helper is not proof of permission denial. |
| Protected audio | Do not attempt to capture or compare it. Choose ordinary, available audio instead. |
| No app audio / No source signal | Confirm the selected app is playing on this computer, then follow the current APP prompt. A quiet source does not identify a permission or connection failure. On Windows, when the DAW uses an ASIO audio device, other apps can go silent; if both use the same device, try Windows Audio or another output. |
| Level match not ready | Choose a clearly audible passage on each source; retry only if APP offers the relevant action. |
| DAW rate unsupported | Use a supported DAW rate for this comparison (44.1, 48 or 96 kHz). Check loaded sources after a deliberate rate change; do not change the rate just to clear a status. |
| DAW playback or input is missing | Check whether the DAW is stopped, playing or unknown. A playing DAW with no detected input is not a stopped DAW. |
| Comparison did not start / interrupted | Confirm playback and normal DAW output, then choose again only if the APP control is available. |
| App list did not load | Reopen APP when available. This differs from a loaded list with no eligible app. |

**Windows: after a DAW crash.** Closing the DAW normally gives the compared app its own volume back. If the DAW crashes or is force-quit while you compare, that app can stay almost silent. Open the DAW again with a Hypha POST in it and the volume returns by itself; or set the app's level in Windows Volume Mixer. Whenever the app stays quiet, even after reopening the DAW, raise that app's level in Windows Volume Mixer.

A normal DAW output receipt is separate from capture, matching and the selected side. The comparison does not establish audio continuity through a transition: listen or use appropriate existing QA recordings to verify each source and the return. A brief dropout, loudness change, or missing return must not be dismissed on the basis of the display alone.

<a id="app-faq"></a>
### Ten APP questions

1. **Where is APP?** In POST, check **2MIX → REFERENCE (REF)**. If REFERENCE and APP are both shown, choose APP. If it is unavailable, read the current notice.
2. **Does an app name mean I can hear it?** No. A name alone does not mean that audio has arrived or is being output. The comparison starts by itself, so play the DAW and the app and check.
3. **Why is Spotify silent in Hypha?** Check normal playback on this computer. Sound playing on another device does not mean it reaches this computer.
4. **Why can't I compare an Apple Music track?** Check that the audio is playing here and available for comparison. Protected audio is not compared. Use a source available for ordinary comparison.
5. **Amazon Music is open; why is it waiting?** An open app is not confirmation of input. Check its playback and which source the screen is waiting for.
6. **What should I select for YouTube?** Select the browser in use if it appears in the list. Check normal playback of the video; do not assume it is another tab or device's audio.
7. **Why can't I hear the app at 100%?** Matching and confirmed output are separate. Wait for the output check and verify which source is audible.
8. **Can I match again without changing apps?** Use **Compare menu → Match levels** when available. The display alone does not diagnose a timeout or missing input.
9. **What happens if I cancel a different selection?** An eligible active comparison keeps its current app. On Windows this applies after the initial match is complete.
10. **Is the DAW button the same as End comparison?** No. DAW switches the audible side; End closes the comparison. **Waiting for DAW output** does not prove return. Verify the normal DAW audio before continuing.

### Measured target quick procedure

Press the DROP AUDIO count to open or close the target controls. Choose B / SONG in the list to return from a target to the song.

1. In **REFERENCE → B**, drop the audio file to compare. A pending import is not a completed measurement; cancelling leaves the earlier targets intact.
2. To make a target from the current A, wait for at least three seconds of its display window, then open **DETAILS → MAKE TARGET**. The limit is sixteen targets. Playing A longer does not make room; select an unwanted target and use **−** to remove its data, not the original audio.
3. Choose a target in **ONE** to compare its measured characteristics with A. A target contains measurements, not audio; pressing **B** does not play that target. Choose playable media to switch audio.
4. If a file cannot be read, is too short or changes during import, the earlier targets are not results for the new file. Follow the displayed reason and select a different file or retry once the update is complete.

**Level matching.** B and V follow A: every second Hypha measures A's gated loudness over the last
10 seconds (BS.1770 gating of the 100 ms momentary history) and moves the audition copy toward
"A − the source's level" with a 50 ms ramp, ignoring changes within 0.5 dB. B uses its Cue's
Integrated loudness from Kirin OS (the whole song when the Cue has no value); V pairs A with the
aligned V content over the same window. Following never raises the copy above
max(−1 dBTP, A's maximum true peak, the source's maximum true peak): at the ceiling it stays there,
keeps following and says how far under A it plays. Following stays within 6 dB of the gain of
that MATCH (the same range as AUTO in the live PRE/POST compare), except lower when the ceiling
requires it. At either edge it keeps following; a difference over 0.5 dB appears as a short status
tag (2.0 dB UNDER A / OVER A (LEVEL MATCH LIMIT)). It automatically matches again when the level returns
within range, using the same MATCH. Only the audition gain changes: A, measurements and Record stay
unchanged. C compares A's gated loudness over
the Cue's length (at least 10 s, at most 10 minutes) with the Cue's Integrated loudness. Pressing C
plays it at once, matched to the A heard so far, and when A has played for the Cue's length (at most
30 s) C matches once more and stays fixed, so that a fixed gain is not set from a few seconds; until
then the status line shows how much of A it has (C MATCHING A 12 OF 30 S). C waits only while there
is no A level at all. **MATCH** on the C page matches again from the current A window. A match without
enough A keeps the current gain and says why. A Check set to original level in Kirin OS plays as is.

**Lowering A to match.** A loud master and a quieter reference cannot be matched by raising the
reference past the ceiling. Pressing the role still plays it: Hypha raises it to the ceiling and the
status line says how far it is under A (2.4 dB UNDER A (PEAK LIMIT)); following and MATCH again do the
same. When the difference is more than 0.5 dB, the page of that role also offers to lower A by the
difference with a button (LOWER A 8.0 dB) at 300 %. The reference then plays at its own level and A
is lowered to it. Nothing is lowered without that press. A stays lowered after the audition, through the other
roles, until RETURN in the footer; RETURN stops the role and raises A over half a second. The roles'
readouts then name the gain against the lowered A. The footer's **RETURN** stays available when the
window is narrow and shows how far A will rise. Pressing **A** selects what you hear; it does not
reset the approved attenuation.
Offline renders and host bypass use the original A level, and measurements and Record are taken
before the monitored level is changed. If POST is bypassed while a role is waiting, enable POST first;
Hypha can then show the original wait again, such as moving to a position inside the song. While A is lowered, pressing LISTEN or BLIND returns it first and then starts, so POST is never lowered
twice.

**One comparison takes POST at a time.** Every button and every internal start asks the same rule:
a Blind waits while B, C or V plays (press A in REF first); other auditions wait while the live
PRE/POST compare holds or returns POST; and B, C, V or a Blind takes over a running live compare
session, whose PRE then needs selecting again.
A refused start says why and changes nothing.

A stop or seek keeps the selection: the same source returns at the same gain once it is ready again,
as in the live PRE/POST compare. On Windows, if a Version source becomes unavailable and then reconnects, choose it again when the notice asks; you hear A until it is ready. An offline render, a local Blind or starting the live PRE/POST
compare clears that held selection, so nothing returns on its own afterwards.

Truncated WAV, AIFF or FLAC cannot be registered. A losslessly encoded copy at the same rate and channel layout retains the decoded samples; PCM bit-depth changes may quantize them. Lossy MP3/AAC (where the installed platform decoder can read them) can change the decoded level, peak, sample rate, beginning or decoded length. Only the actually decoded length is played; an estimated tail is not played. For a sample-aligned comparison, use the same lossless source and measure the selected file; MATCH uses its measured loudness and peak, not the figures of a different encoding.

Sample-rate conversion
of the audition copy is automatic (the source file is never changed). On B, C and V (and Version Blind), a mono source on a
stereo track plays its one channel on both sides, unchanged. Two equal channels read 3.01 LU louder
(BS.1770) than the mono file Kirin OS measured, so MATCH, following and the gains shown before the
role plays add 3.01 LU to Kirin OS's value; the LUFS-I figures still show Kirin OS's value. A stereo
source on a mono track is not mixed down: the role says so and A stays live. Lowering A for a Blind whose
match exceeds the ceiling still requires explicit approval. Offline render, a missing or changed
source, or a failed check leaves A playing.

**Status.** The status line says one of three things, with a dot: ready (cyan: what plays
and how its level is held — following A, held at a limit with its remaining difference, matched
and fixed, or original level), waiting (gold: what it waits for and how it proceeds, such as playing the DAW), or
unavailable (grey: the reason and its one fix, such as ranking a Reference set in Kirin OS). Its parts are in
order of importance — how the role plays, how far it is under A, then the rest — and where the line is
narrower than all of them it shows the parts that fit whole instead of cutting one; pointing at a
shortened line shows it whole across the footer row. At 150% and above, B can use the bottom left of
the footer, where the other pages show LIVE or HOLD; C and V keep their status inside the page.
At 100% and 125% the line is at the bottom of each Reference page. At 100% on B, C and V,
the continuing “Measurements saved; waiting for Kirin OS audio (auto link)” notice is hidden; short feedback for a
pressed action is shown on one line. The OS connection badge is hidden at 100%; the status line reports
when Kirin OS is needed, and the badge is visible again at larger sizes. A notice in the footer takes
its place while it shows; when the line carries an approval or VERSION BLIND, the line moves back to
the bottom of the page instead, so neither is hidden. A role that cannot be heard yet stays clickable
and explains itself. A wait never runs on
silently: past its limit (Kirin OS answering, 5 s; checking, loading or preparing a source, 10 s;
alignment, 30 s of play; A's level for MATCH, 10 s of play) it turns unavailable with its reason and
fix, shown even under the start guide, and returns to ready once the source is. C's MATCH does not give
up: it waits for A and applies once A has played enough, with no second press. While V changes to
another Version, the previous Version keeps playing while Hypha looks for the new one's position; V
does not return to A after a time limit. While
Kirin OS prepares the song of a Reference set or CHECK set, the line says what Kirin OS is doing in its own
terms — how many songs it prepares first, checking the file, waiting for another measurement — and a
file Kirin OS cannot find turns the line unavailable with the retry as its fix (Kirin OS publishes
this beside its heartbeat; nothing is shown once Kirin OS closes). Blind keeps its own line and never
says which source plays or how it is matched. Pressing a role while it is still preparing
(publishing a new choice, verifying, loading or aligning its source, or measuring A) waits for it
and plays it as soon as it is ready, as when you press it while the DAW is stopped; a step only you
can change (outside the Cue, no match in this passage) or a match that cannot be made is explained
instead. Ten seconds after the press the line says **A PLAYS UNTIL READY / PRESS A TO STOP WAITING**
(準備できるまでAを鳴らします / Aで待つのをやめる): A plays meanwhile, pressing A stops the wait, and the
role still plays by itself once it is ready.

**Pages.** Each role has its page at 300% (900×600) and above. C works at every size without changing the
window: choose a Check and press C once to listen. If C is not ready, the status explains why. V also works at every
size: choose a Version and press V to listen. Starting Version Blind opens its separate full-window screen. At every size,
the B page chooses the Reference set and the song, also while A plays. At 100%, open DETAILS for LOOP and FOLLOW A;
above 100% and below 300%, FOLLOW A sits beside the song. At 300% LOOP and FOLLOW A sit above the B song list and in C's Cue row. On C, open DETAILS to adjust the FOLLOW A offset.

- **B**: the songs of the chosen Reference set on the left (number, title, Cue LUFS-I from Kirin OS, the
  current MATCH gain of the playing song, and PLAYING / READY, or for a song being prepared what Kirin
  OS is doing: 2 AHEAD, CHECKING, WAITING or NOT FOUND) and **Balance** on the
  right: A over its window, 10 seconds unless you choose another (gold), the chosen song (cyan) and the set's p10–p90 range, each
  song shifted to the level B plays it at. Before A is available, songs and targets are drawn at the selected song’s loudness (or the median available song loudness), with MATCHED TO EACH OTHER (各曲の音量をそろえて表示 in Japanese) in the header; when A arrives, the chart uses A matching. Only items without Integrated loudness remain unshifted (LEVEL NOT MATCHED). This drawing alignment never changes MATCH or playback gain.

  No genre curves are supplied. B plays and is measured over
  its default Cue: for a song left on the whole track in Kirin OS, that is the chorus candidate, or the
  loudest 30 seconds when no chorus is found; the legend names the part and its times
  (B CHORUS 1:02-1:24), and the C page legend names C's part the same way. The list starts with A's row
  (its last 10 seconds, gold) and shows, for every prepared song, the gain MATCH would play it at; the
  playing song shows the gain applied. The legend's TARGET RANGE is the band between the set's songs
  (p10 to p90 per band, each at the level B plays it at).

  It takes two songs with measured values; with
  fewer there is no band and the legend does not name one.
  **ONE / ALL** at the top right of Balance chooses what it draws. ONE is the view above. ALL draws A
  (gold) with the lines you show: each row's number becomes a box that shows or hides that row's line,
  as many at once as you like.

  It only changes the chart; B still plays the one song you chose. The first
  ALL shows every song and target. Newly imported or made targets are shown immediately; a line you explicitly hide remains hidden until you show it again. A line keeps the colour it was given until you hide it, whichever
  others you show or hide, and a box takes its line's colour.

  The legend names the lines shown in up to
  three rows and ends with how many more (+12). Pointing at a row, or near a line on the chart, draws that
  line stronger and the others fainter and reads A and that line at the pointer. In ALL the measured
  targets follow the songs, in the order added, at the level B would play them at (state
  DATA); choosing one in ONE draws it with A. Pressing B to hear a target says it has no audio.

  In ALL, **LINES / SHAPE / ALL SHAPE** beside
  ONE / ALL chooses how the chart draws them, and the one that is on is lit. LINES draws each line
  turned on. SHAPE draws, instead of those lines, their mean and a band from the lowest to the highest
  value in each band; the numbers still choose what goes in, and the legend counts them (MEAN OF 3,
  RANGE OF 3). ALL SHAPE builds the same mean and band from every song of the set and every target,
  whatever the numbers say (MEAN OF ALL 20).

  With one item the band closes onto its line; with none,
  the chart says to turn songs on. A stays its gold line on top, and pointing at a row draws that one
  item's line thinly over the shape. The list scrolls when its rows do not fit, and moves to the chosen
  song. ONE or ALL, how ALL draws and the lines shown are saved with the project (earlier versions of
  Hypha ignore them).

  Below 300 %, a compact Balance shows the current ONE or ALL selection,
  with the same line colours and numbered legend. At 100 %, ONE / ALL and the chart stay visible with DETAILS closed; open DETAILS for the playback and target controls, then close it to restore the chart.
  Point at BALANCE to read the frequency and level at that position. The point reading is not
  shown when the pointer leaves the chart; hiding it does not hide the chart or change playback.
- **C**: CHECK SET, the song, one Check selector, the Cue, and MATCH. At 100%, the CHECK SET and Check
  selectors, MATCH, LUFS-I, MAX TP and one status line remain on the page. Open DETAILS for LOOP, FOLLOW A,
  Cue selection and CUE / SONG; close it to return to the simpler view. C uses only the song, Cue and bands chosen in Kirin OS; measured targets belong to B. C's status line stays at the bottom of its own page. At 300%, the first view in the Check definition
  fills the main area; DETAILS opens its other views, the FOLLOW A offset and the timeline without
  changing sound or comparison. Where space allows, one line says what C will play, even while A is playing.
  It distinguishes a looped Cue from FOLLOW A, and names the measured comparison separately when available.
  The line is hidden at 100% and during Blind. If a new Check requires a different song, the status names the
  change for six seconds, then returns to the current status. Important warnings keep priority. The comparison is
  the Cue, with its p10–p90 band as TARGET RANGE, against
  A over its window, the Cue's length unless you choose another; below it, the four-band Balance difference (20–250 Hz, 250 Hz–2 kHz, 2–8 kHz, 8–20 kHz) under
  the heading A - C (dB) (A − C（dB） in Japanese), read as 3.7 LESS or 0.5 MORE (3.7少ない, 0.5多い),
  and the Cue's place in the song with its loop and the playing position (in FOLLOW A, the whole song with
  FOLLOW A and the offset). **CUE / SONG** at the right end of the Cue row chooses what C is compared
  over; it changes neither what plays nor MATCH. CUE is the comparison above. SONG compares C's whole song
  (the whole-song range Kirin OS 1.7.0 and later publishes for every song) with FROM START: what A played
  in each 100 ms step of the DAW timeline, counted from its start, where playing a step again replaces it,
  so a loop or a seek does not count a passage twice (after a start or a seek, A is taken from the next step
  boundary, and the loudness joins only steps played in one go). The legend reads FROM START 2:41 (how
  much of the timeline A holds) and C SONG 0:00-4:55, the chart and the four bands set both whole songs to
  the same loudness, and the time bar frames the whole song in gold with the Cue C plays as the inner box.
  FROM START keeps the first 30 minutes of the timeline, is not saved with the project, and is emptied
  by RESET A SPAN, the one item of A's list in SONG; a new sample rate or channel count empties it too, a
  new C song does not. Changing Check keeps the selected source when that Check includes it. Otherwise C
  selects the first available source and the status line explains why. SONG compares Checks whose charts
  are spectra; on a Check with range strips SONG remains selected, but C compares its Cue and says why.
  SONG comparison returns on the next spectrum Check. A Check meant only for listening has no CUE / SONG
  switch because it has no measurement chart.
  An older record also shows whole-song values when it contains a real whole-song range. Without that range,
  C keeps the Cue and the status line says C WHOLE-SONG SPECTRUM
  UNAVAILABLE / USING CUE, also while C plays. When A plays past 30 minutes it says A FROM START HOLDS
  THE DAW'S FIRST 30 MIN. CUE or SONG is
  saved with the project. A Check
  that looks at dynamics, loudness, stereo, waveform or transient compares range strips: for each
  fact, A (gold) and C (cyan) bars from p10 to p90 of the window with a mark at the median, and the
  medians on the right, with the difference on A's line — crest (sample peak/RMS) and loudness movement (LUFS-S around each median,
  read as p90 − p10) for dynamics, LUFS-M for loudness, width (S/M) and correlation for stereo, peak
  and RMS for waveform, and attack (each hop's peak minus its LUFS-M: how far the peaks stand out,
  made smaller by limiting) and onset for transient. The facts are Kirin OS's per-hop definitions
  (crest 20·log10(sample peak/RMS); width √(mean S²)/√(mean M²) × 100, up to 150 %; correlation
  ΣLR/√(ΣL²·ΣR²); LUFS at the end of the hop), so A's 100 ms bins are regrouped into C's hop
  (for example, two bins per 200 ms hop). Loudness facts (LUFS-M, peak, RMS) are shown at the level
  C plays at. Until A has 3 seconds only C is drawn (A NOT MEASURED).
  For a Kirin OS reference below 40 kHz, A keeps its full spectrum. The reference line ends at the last band below the limit in the legend.
  B, C and V describe each difference with A as the subject. The labels use words instead of signs: A 0.12 LOWER, A 10 pt NARROWER, A 1.2 LU QUIETER (Aが0.12低い, Aが10 pt狭い, Aが1.2 LU小さい). When the difference rounds to zero, the label reads A SAME AS C (AはCと同じ). The metric cards read A, C and A - C (A − C) with the size of
  the difference and its unit and word under it (1.2 / LU QUIETER); at 200 % and below each card is one
  line, LUFS-I A 1.2 LU QUIETER.
- **V**: choose the Version and see the main same-section TONE comparison. DETAILS is closed at first;
  open it to choose WHOLE, TONE, DYNAMICS, STEREO or LOW END (全体・音色・ダイナミクス・ステレオ・低域).
  The separate MOVEMENT, ATTACK, ONSET and CORRELATION choices keep those facts available on compact screens,
  where VERSION BLIND is also in DETAILS below 300%. At 100%, the main page keeps the Version selector, TONE comparison and one status line.

  V's items are fixed and separate from C's CHECK SET, whose
  Checks each come with their own reference songs (comparing Versions of the same song needs no
  CHECK SET). WHOLE is the song timeline: A above V,
  peak outside and RMS inside, only observed A regions drawn and older passes dimmed. Select a region
  for the shared LOUDNESS (3-second endpoint) or CREST comparison, or use FOLLOW to return to the play
  position; these controls never seek the DAW or switch audio. The other tabs compare A and V over
  the same aligned section: TONE the full-range spectrum, LOW END 20–250 Hz, DYNAMICS the crest and
  loudness movement beside the attack and onset, and STEREO the width and correlation, as range strips
  for A and V over the last 30 seconds of that section (both measured by Hypha on the same frames),
  with the first fact over time above them (A gold, V cyan, scaled to the lines).

  The footer entry **LIVE BLIND** starts the PRE/POST comparison; it is separate from VERSION BLIND.
  In a narrow window, choose a Version and open DETAILS, or press E to open DETAILS and request Version Blind. If A needs to come down, check the amount and approve it on screen. Shrinking the window keeps the same pending request. END cancels it.
  VERSION BLIND opens from this page and runs on the same screen as the PRE/POST **BLIND**, over the
  whole window: switch **SOURCE 1 / SOURCE 2** while the DAW plays, **REVEAL** once both
  have sounded, and BLIND RESULT names them (1: A / 2: V or 1: V / 2: A, drawn at random each time) while you keep switching. **END** returns
  to A, and says by how much A rises when Blind started with A lowered. The graphs and their
  accessibility content stay hidden until END; they are on the V page afterwards.

  **AUTO** finds the Version you are working on: while Reference is open, Hypha measures A's Kirin
  fingerprint (the definition Kirin OS uses) and compares the last 30 seconds with each Version's
  fingerprint, first within ±30 s of the DAW position and, only when nothing there qualifies, anywhere in
  the song, so a song that starts later on the timeline (an album session) is found too. The best Version that Kirin OS would
  call the same song is marked AUTO — another mix of your song counts. The mark follows the same rule as
  the choice, so close Versions do not trade it every few seconds, but it is updated on its own: after you
  choose a Version by hand, AUTO may mark another one. The mark is a suggestion, not necessarily the
  Version you hear.

  The list shows the Versions of that song
  and of the chosen Version, with the Version adopted in Kirin OS marked ADOPTED; other songs sit under
  OTHER SONGS, and until a song is known every Version shows, song by song. Because 30
  seconds can resemble another song by chance, a match also needs A's loudness contour to follow the
  Version: correlation 0.3 or more at agreement 0.70 or more, or, near the DAW position only, correlation
  0.5 or more at agreement 0.62 to 0.70. Away from the DAW position only a strong match (agreement 0.70
  or more) counts. When no Version is chosen,
  the AUTO one is chosen once it is the best twice in a row; AUTO changes only V's choice and never
  stops B or C, and never changes V while V plays or waits to play.

  A Version chosen by hand is never
  replaced; a Version AUTO chose is replaced only when another is better by 0.02 twice in a row (while AUTO's
Version briefly drops out of the match, its last agreement stays the bar).

**A's window.** The legend's A label on B's Balance (300 %) and on C's spectrum charts (200 % and 300 %)
opens a list: 3 S, 10 S, 30 S, CUE and ALL remain quick choices; SECONDS accepts 3–600 whole
seconds, confirmed with SET. The range and unit stay beside the input. Invalid input keeps the
selection. Each role keeps its own choice in the project, with defaults omitted from state. CUE is
the length of the Cue the role plays, up to 10 minutes, even when MATCH uses a longer window for a Cue under
10 seconds; ALL is everything held, up to 10 minutes. The list changes only how A's line
is summed: what you hear, MATCH, tracking and the range strips stay as they are, nothing measured is dropped,
and the new window shows at once. The level the songs are aligned to on these charts stays that of MATCH, so
over a long window a quiet passage in A can sit below them. RESET A SPAN in the same list drops what A holds
for this line, including sound still on its way to the meter, so sound from before a change does not mix in; a seek or a gap in the audio does that by itself, and so does leaving the
Reference page. The legend gives what is really held (A LAST 4 S, A LAST 4:05), and under 3 seconds A has no line (A NOT MEASURED). When the band centres differ, the chart labels the frequency of a shared band and shows the difference there. With no shared centre, it shows --- instead. To make a target from a file, use a supported sample rate such as 48 kHz.

At 300 % on B, C and V, pointing at an item shows one line over the footer on what the item measures and what it is for (CREST, the four bands, Blauert's bands, WHOLE and so on), as a loudness meter's help bar does, across the whole footer row as on the other pages; it returns to the status when the pointer leaves. The controls' own help goes to the same line instead of a popup there.
**Show hover help** turns both off; below 300 % the popups stay as they were.

A is gold and the compared role is cyan on every page; colour never scores a result. A is drawn as the thicker line underneath, so both lines stay visible where they agree. Spectrum charts carry frequency ticks (50 Hz to 10 kHz, or 30 to 200 Hz for a low-band Check). Pointing at a chart reads the frequency, the note below 1 kHz and the value of A and of the compared curve as they are drawn, gain included, and on B and C the low and high of the target range (TARGET -26.1 TO -19.8), on a second row where the chart is narrow; where a curve has no band there is no number. A low-band chart also tags the highest
peaks of A with frequency and level. Its bands are too wide to name a note at a peak. Full-range spectrum charts
(B's Balance, C, and V's TONE) also shade Blauert's directional bands — 300–400 Hz, around 1 kHz
(891–1122 Hz) and 3–4 kHz — and read how A's 1 kHz sits against the mean of the other two compared with the other role: at the top right on C and V's TONE when the chart has room (1k vs 300-400·3-4k / A 1.2 dB LOWER;
300-400·3-4kに対する1k / Aが1.2 dB低い), and on B's Balance on a row under the chart when ONE is chosen
(1 kHz level vs 300-400 Hz and 3-4 kHz: A 1.2 dB below B; with ALL it is not shown). In loudspeaker stereo, more at 300–400 Hz and 3–4 kHz tends to sound present and near, more around 1 kHz diffuse and far, mostly on familiar sounds; Hypha shows the decibels only, never near or far. It is a difference within each song, so it needs no level matching; it reads the 64-band medians of both sides, and is not shown when a band is near silence (−100 dBFS or below). The four-band Balance cannot show it: its
250 Hz–2 kHz band holds both 300–400 Hz and 1 kHz. A Check that Kirin OS compares by listening (no measured view, such as Vocal balance) says so on C instead of showing a chart. V's tabs are matched with the alignment's level even while V is not playing. Until
Kirin OS has measured a Cue, C is compared over its whole song, as MATCH is, and the status line says so with the fix (measure the Cue in Kirin OS). The whole-song spectrum stands in only when Kirin OS measured the song every 100 ms, A's definition; for a longer song C shows no spectrum and the status line says why. Standard names from
Kirin OS (Check sets, Checks, automatic Cues, a new Reference set's default name) read as Kirin OS's English names, whatever language they were saved in. On the Japanese screen a name reads in Japanese where
Hypha has its Japanese (the Check sets, for example, also when ranked "1 / 3"); simple English names
(Dynamics, Stereo, Set 1) stay in English rather than turning into katakana.
Names you give stay as written. A role waiting for the DAW is marked on its button and named in the status line.

**Same definition, same section, same level.** For each Cue Kirin OS publishes values computed every 100 ms: the 64-band spectrum (the largest bin of each band of a periodic-Hann FFT, p10, median and p90 over the Cue) and the four-band Balance (band power sums). Hypha measures A with the same definition — not the FREQ page's spectrum, whose definition reads several dB differently on noise — over the same length, and compares at the level the role plays at. V is measured by Hypha the same way over the section aligned with A.

A is compared live: while REF is open and the song plays, Hypha measures A for the role you are looking at (B, C or V) and fills V's WHOLE timeline as you play. The page decides what is compared;
MAKE TARGET can preserve the displayed A window's measured facts for a later comparison on B, without capturing audio or running a second analysis. The older A capture format is skipped on reopen
(it neither changes the display nor uses analysis) and is dropped at the next save.

**APP verification boundary / APPの実機確認**

A listed app, a completed match indicator or a DAW button is not evidence of the whole route. Use local, supported audio; verify received audio, audible switching, and the return to the same DAW after ending. Spotify or Amazon Music support is not universal across apps, accounts, tracks, formats or outputs; protected or remote-only audio is not a valid comparison input.

アプリ名、音量合わせの完了表示、DAWボタンだけでは往復の確認になりません。この端末で利用できる音を使い、実際の受音・聴感での切替・終了後のDAWへの復帰をそれぞれ確かめます。Spotify・Amazon Musicの全条件を保証せず、保護された音声や別端末でのみ再生中の音は確認に使いません。
