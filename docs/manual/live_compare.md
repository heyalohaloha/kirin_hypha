# Live PRE/POST compare

LISTEN switches between PRE and POST of the same chain while the DAW plays, with MATCH and AUTO
for level. Where Hypha cannot confirm the timing between PRE and POST, POST plays and PRE returns
once the timing is confirmed. This page lists the host conditions for Pro Tools, Logic, Studio
One / Studio Pro and REAPER.

## Your first run

1. Insert PRE and then POST on one track, and select that PRE in POST.
2. Play the DAW and choose **LISTEN** in the footer or **MENU**.
3. Press **MATCH** to even out the level.
4. Switch between **PRE** and **POST**, then press **END**.

[Back to the README](../../README.md#the-full-manual)

## LISTEN in one pass

1. In POST, select the PRE in the same chain. While the DAW plays, explicitly choose **LISTEN** in the footer when shown, or from **MENU** when available. Seeing the control or restoring a project does not start LISTEN.
2. Choose **PRE** or **POST**. Check which source is audible; if timing is unconfirmed, the displayed fallback is not a completed PRE listen.
3. Use **MATCH** for level comparison and **END** to finish. LISTEN itself creates no result file.

**日本語：** POSTで同じ経路のPREを選び、DAWを再生して、表示されている **LISTEN** を押します。フッターに無い場合は **MENU** を確認します。
**PRE／POST** を選んだら、実際にどちらの音が鳴っているか確かめます。**MATCH** は音量合わせ、**END** は比較の終了です。
プロジェクトを開いただけでは始まらず、LISTENの比較結果ファイルも作られません。

## Compare with audio from another app

On macOS 14.2 or later or Windows 11, open **POST → 2MIX → REFERENCE → APP**. Use
**APP   Choose an app** (or **Choose APP** in a narrow window) to choose an app playing on this
computer, then play the DAW as well. Choosing an app does not switch the output. Real audio must
reach both sides. The initial match
uses ten seconds of accepted audio from each side, not ten seconds measured from clicking APP. The
DAW sample rate must be 44.1, 48, or 96 kHz, on macOS and on Windows.
The goal is matching loudness with the DAW. −1 dBTP is the upper true-peak limit for the
app monitor, not a target to raise every app to. If this limit prevents the app from
matching the DAW, read the remaining difference before judging the comparison. Peak reduction during audition is displayed separately after a valid three-second window, not as instantaneous gain. If only one side has sound, play the other side. A prior level match does not confirm that both
inputs are present now. Protected or inaccessible sound is not compared.
To hear only the mix without ending the comparison, select **DAW**. To finish, choose
**End comparison (return to DAW)** from the APP options. Confirm normal DAW output before
rendering; switching to DAW does not in itself end the APP session. A reopened project
needs a new choice of app. APP does not save its audio, selection, or a
comparison result file for Kirin OS. Hypha's **Open in Kirin OS** is for saved
MEASURE results, not an APP comparison. On Windows, cancelling the picker is different from failing to receive audio from a selected app. On Mac, ending a comparison deselects the app before the helper finishes. Confirm that normal DAW output has actually resumed. This workflow is separate
from PRE/POST LISTEN.

**日本語：** POSTの「2MIX → REFERENCE → APP」で比較するアプリを選び、DAWとアプリを再生します。
選択と受音は別です。片方の音が途切れたときは、前回の音量合わせと今の入力を見分けられます。
音量合わせの目標はDAWと同じラウドネスです。−1 dBTPはアプリの試聴音のピーク上限で、そこまで
上げる設定ではありません。上限で音量が揃わなければ、残った差を確認します。試聴中の「大きい所を X.X dB 下げています。」は別の値で、3秒の確認が揃うまでは表示しません。
APPでは音声や選択、Kirin OSで開く比較結果ファイルを保存しません。「Kirin OS で開く」は保存済みの
MEASURE結果の操作です。書き出し前は比較を終了し、DAWの出力へ戻ったことを確認します。

[日本語](watched_level_after_stop.ja.md)

Ordinary experimentation is continuous: adjust intervening
plug-ins, track faders, mute/solo or automation, edit loop ranges, and open or close windows while
comparing. Unrelated project edits do not change the chain proof. Unverified PRE is never played;
LISTEN and BLIND retain your choice and return automatically when fresh proof is available.

Switch between PRE and POST of the same chain while the song keeps playing. When you select PRE,
POST plays the input that PRE received, lined up with what POST is processing by the DAW's timing
and delay compensation. Where Hypha cannot confirm that line-up, you hear POST, and PRE comes back
by itself as soon as it can confirm it again. Short checks are quiet and the selected PRE button
stays selected. Measurement and Records are never changed.

LISTEN, level matching and BLIND are available in macOS AU, VST3 and AAX, and Windows VST3
and AAX. A host that reports neither a continuous audio clock nor its output latency gives Hypha
nothing to line PRE up with: Hypha then says **This DAW has no verified audio clock; PRE is
unavailable (POST)** and you keep hearing POST (Ableton Live 10 Lite's VST3 is one). Logic AU supports continuous and cycle playback. REAPER VST3 uses its processing
counter, calibrated against compensated project positions; its measurement clocks keep their
own rules. [REAPER loop conditions](#reaper-listen-timing) are described below.

**Cubase:** Cubase 16.0.5 on macOS (VST3) has its own timing check for cycle (loop) playback. It also
requires PRE and POST to agree on each block before PRE is played.

**Pro Tools:** use the signed AAX Native release in regular Pro Tools, with delay compensation
enabled. PRE and POST can be true mono or stereo (multichannel) instances. A multi-mono insert
measures each channel independently and does not offer live comparison, because Pro Tools can
process those channels in parallel. The comparison clock uses Pro Tools' reported timing and
delay-compensation state, available from Pro Tools 12.6. Loop playback without a selected range
is treated as linear playback. If timing cannot be confirmed, POST remains audible and the
comparison resumes when confirmation returns. END stays available throughout.

An I/O (hardware) insert can sit between PRE and POST. Pro Tools may not compensate all of that
path's delay. When Hypha can judge the audio and PRE is early, it reads PRE that much later and
the status line says so, for example **PRE 21.33 ms aligned**. Turn off **Align PRE automatically**
in MENU to hear PRE where the clocks put it. LISTEN and BLIND across an I/O insert were measured on
Pro Tools Developer 26.4.0.5 at 48 kHz with hardware buffers of 256, 512 and 1024 samples.

Historical test, version 1.1.51: PRE/POST loading, exact pairing, normal audio, offline bounce and saving/reopening were checked in regular Pro Tools Native on Intel macOS and Windows x64. Those results do not verify this version, and the old recording feature exercised then is no longer offered.

**Studio One / Studio Pro:** the VST3 comparison profile accepts Studio One 6–7 and Studio Pro 8
with a readable native version. The measured profile is Studio Pro 8.1.2.113407. Separate
real-host measurement checks confirmed zero FREQ, SHARP and PSB differences with a
4096-sample delay and loops in Studio One 6.6.3 / 7.2.3 and Studio Pro 8.0.2 / 8.1.2 on macOS,
and Studio Pro 8.1.2 on Windows.

In another AAX host, a looped selection that cannot be proven asks you to turn loop playback
off while POST plays. Brief timing checks keep your selected controls and stay quiet. After
three seconds without recovery, the status area explains the observed cause and remedy.

<a id="reaper-listen-timing"></a>
**REAPER LISTEN timing (1.1.51; stereo output checked in REAPER 7.71 on Intel macOS).** Both PRE and POST
must use VST3, mono or stereo, in the same compensated chain. The executable/version policy is the
same as [REAPER's measurement certificate](observation_domains.md#sharp--how-perceptual-brightness-changed-over-time). Each instance counts the frames it actually
processes; eight consecutive agreeing linear blocks establish the offset between those independent
counters. An unverified block plays POST immediately. Named LISTEN can reacquire after an identified
stop or seek; BLIND keeps the same hidden assignment and resumes after fresh proof. Saving or reopening restores no
selection or MATCH permission.

The first loop can establish its offset using REAPER's live `chain_pdc_actual` observation.
The supported route is a normal two-channel track with mono/stereo inserts, exactly one PRE and
one POST in that order in the main serial FX chain. Input/take FX, containers, parallel FX,
oversampling, outboard inserts, special PDC modes and unreadable identities are withheld from this new route.
The message thread reads the public host API, binds every FX GUID and its order to the live
project/track/process, and discards pre-playback observations even when the API reports success.
Two agreeing observations with callback progress are required. API/identity/configuration changes,
stop/seek, prepare or stale audio callbacks revoke the observation. Project-wide edit counts only
reject edits during a read; unrelated track edits do not change the chain fingerprint.

The address limit is **actual chain delay + 8192 samples**; the supported actual delay is at most
65536 samples. The allowance covers relative PRE processing and block boundaries, not the DAW's
playhead render-ahead time. The complete age interval must lie in PRE's measured native linear
segments and have exactly one matching address. At PRE's first observed block-boundary wrap,
both the segment before the wrap and the segment after it remain available, so POST can still
read the delayed tail. Once the loop length is measured it must exceed the limit; the ring must
also exceed it. Incomplete coverage, ambiguous addresses and unverified wrap boundaries keep
POST playing. This permits entry during the first lap after observation/calibration and PCM
availability; it does not promise immediate output on the first callback. MATCH still needs
at least three seconds of continuous proven audio. Without the API proof, the existing linear
calibration and its 73728-sample verified-address envelope remain available.

The timer normally reads at 50 ms. Evidence expires after 500 ms without refresh or two seconds
of processed samples without a fresh observation. Expiry withholds PRE for that block; the same
fingerprint and delay in the same run can resume LISTEN or BLIND with its approved gain. A changed
proof still revokes K; both LISTEN and BLIND resume only after new proof. Idle instances check at 250 ms;
only relevant playing instances inspect the API at 50 ms. These are freshness limits, not a guarantee
that a host report precedes an audible PDC change. Dynamic API notification order, scheduling
outside the measured conditions remain host tests.

Timing measurements used REAPER 7.71 on macOS, 96 kHz, stereo, 512-frame blocks, anticipative FX
processing off and on (200 ms render-ahead). Reported 4096→0 latency changes and bypass reductions
were detected in the same POST block in all 12 measured transitions: the observed undetected window
was **0 ms**, at callback resolution. Reported 0→4096 increases, including bypass release, preserved
the correspondence because REAPER processed upstream FX ahead. This is a reduced timing sample,
not a guarantee for every host version. Separate signed-release checks in REAPER 7.71 on Intel
macOS verified LISTEN and BLIND output, recovery during the tested edits, END, and session reopen;
the timing measurements above retain their own narrower scope.
Unreported latency changes were not detected by the clocks; an independent negative test remained
misaligned for about seven seconds until playback stopped. Every intervening
plug-in must report latency correctly and REAPER must compensate it. No clock-only rule can repair
an unreported delay. The REAPER results do not establish native Windows REAPER acceptance or coverage of every
rate, buffer size, delay, and plug-in configuration.

Some DAWs, including Logic Pro and Cakewalk (Sonar), take letter keys first. Click the Hypha window before pressing a key;
if it still does not work, use the on-screen buttons to do the same thing instead.

1. In POST, select the exact PRE pair. Before starting, use **MENU → MATCH SPAN** to choose
   **LAST 4 s** (the default) or **ALL PLAYED**. Use the **LISTEN** footer button when shown, or **MENU → LISTEN** when available.
2. Play the DAW and choose **PRE** or **POST**. Each switch crossfades over 5 ms. The next LISTEN
   starts on the side you chose last, saved with the project; BLIND and A/B always start on their
   own terms, and opening or restoring a project never starts LISTEN.
3. Press **MATCH** to level PRE to POST.
   - **LAST 4 s** uses the existing paired measurement on the latest four seconds of confirmed
     playback. If the loudness comparison has too little signal, it can compare the energy of
     paired short events such as drum hits instead.
   - **ALL PLAYED** uses BS.1770 gated integrated loudness on confirmed PRE/POST audio since
     LISTEN started. It counts repeated playback across loops and seeks, but does not scan the
     file or count skipped audio. It does not fall back to short-event matching.

   Both spans require at least three seconds of usable playback and limit the match to ±24 dB.
   A press before that waits, and matches by itself once three seconds have played. If no match can be
   made within 10 seconds the notice says why and LISTEN keeps its level; for a span that stayed too short
   it is **No MATCH: play at least 3 seconds** (**3秒以上再生してからMATCHします。** in Japanese).

   Keep playing, then press MATCH again. A difference beyond ±24 dB is not applied, however long you play. If you see “MATCH over 24 dB. Check levels”, check the levels at PRE and POST.
   If ALL PLAYED loses some audio, the notice is **ALL PLAYED lost audio. END and restart.**

   Use END and start a new LISTEN rather than continuing to wait in the same session.
   The project remembers the span but does not start LISTEN when opened.
   Re-saving in an older Hypha without this setting discards the choice; the next time you open the project in a version with MATCH SPAN, it uses **LAST 4 s**.
   The choice applies to LISTEN only.

   BLIND carries over an eligible, fully applied LISTEN MATCH
   from either span; without one it prepares a match using its usual recent window. The choice
   does not change AUTO, Reference MATCH or A/B MATCH. When space permits, the PRE control shows the
   applied gain, for example **PRE +3.2 dB**. If PRE would have to rise above the larger of −1 dBTP and
   the measured true peaks, which is common with a loud, limited master, MATCH offers two choices. The numbers below are examples.
   - To match levels, choose **Lower POST by 7.00 dB; PRE stays at its level**. If space permits, the POST button then reads, for
     example, **POST −7.0 dB**.
   - To keep POST at its current level, choose **Raise PRE by +2.00 dB only (TP LIMIT)**. MATCH reads **TP LIMIT**, PRE stays quieter than POST,
     and Hypha reports the gain a full match would need.

   Closing the menu changes nothing. MATCH is fixed: it does not follow later level changes, so
   after changing the chain use **MATCH again** in MENU. Each session starts PRE at unity gain. If a raised PRE
   would still peak above the ceiling later in the song, that block plays POST. PRE returns
   automatically when it is safe at the approved gain. BLIND does not play POST there: it matches
   on the quieter side for the rest of the trial ([BLIND](blind.md)). A new gain while PRE plays glides over 50 ms instead of jumping.
4. Once matched, press **MATCH** again to turn it off: PRE returns to its own level and a lowered
   POST rises back to where it was when LISTEN began, in half a second. Press it once more to turn
   the same match back on, with the same gain, ceiling and approved attenuation. If PRE now peaks
   higher, a raised PRE stops at the ceiling and MATCH reads **TP LIMIT** with the amount it needs
   (with AUTO, the status line says how far PRE stays under POST). While MATCH is
   off, AUTO rests and BLIND makes its own match.

   **MATCH again** (a new measurement) and **AUTO**
   are in MENU and on the AUTO key. With AUTO, PRE follows POST:
   every second of playback Hypha measures again and moves PRE once it is 0.5 dB or more away. The
   control reads **AUTO**. AUTO never moves POST, never raises PRE above the ceiling approved at
   MATCH and moves PRE at most 6 dB from that MATCH, except lower when the ceiling needs it.

   At a
   limit PRE stays there, AUTO keeps following, and the status line says how far PRE is from POST.
   After a loud passage PRE stays down until the next MATCH, so the level does not pump. Silence
   changes nothing. AUTO is not available after a TP LIMIT match, and it stops at END.

   Hiding the editor rests AUTO at its last gain. It continues from the same MATCH when you show the
   editor again in the same LISTEN; if it cannot, the editor says it stopped. These values are
   experimental until listening tests settle them.
5. Press **END** once to end the comparison and clear MATCH. If POST was lowered, the button
   names the rise in advance, for example **END +7.0 dB**. Hypha first returns from PRE to POST,
   then restores normal POST level within half a second. While the DAW is stopped, the rise uses
   a short ramp of up to 5 ms. If the DAW sends no audio callbacks for half a second, Hypha completes
   the return state during that quiet. The first audio block afterward starts on POST and uses the
   same short ramp to reach normal level; the ramp may continue across short blocks.
6. Closing and reopening the window keeps LISTEN, MATCH and the same BLIND trial running, with its
   answers and its **BLIND RESULT**. Open **SAVE IMAGE** again from that result if you want to save it.
   A changed pair, format or restored saved state ends the old comparison and holds approved attenuation.
   **RETURN +7.0 dB**, for example, explicitly restores normal level. Offline render, a bypass
   the DAW reports, and another audition are never attenuated. Measurements remain before this path.
   Hypha cannot distinguish a realtime bounce from ordinary playback. A realtime bounce during LISTEN, BLIND or A/B records what you hear.
   Each Hypha instance shows “Before a realtime bounce, press END and wait for the level to return” once, when you first start a comparison.
   Press **END** and wait for normal output before exporting.

Logic's cycle path relies on every intervening plug-in reporting its latency correctly and Logic
compensating it. Set Logic’s Plug-in Latency Compensation to **All**.
Off, Audio and Instrument Tracks on auxiliary/output chains, and Low Latency Mode require
separate host acceptance; an unreported bypass or delay cannot be inferred from clock equality. Equal presentation values are accepted together with the
render proof; they cannot distinguish zero latency from an unreported delay. A latency-changing
setting can also leave a short interval before its change becomes observable. Hypha cannot repair
that missing host information. The callback proof and regression fixtures do not replace actual
host acceptance for low-latency mode, auxiliary buses, live inputs, other buffers/rates or dynamic
PDC changes. An unverified block plays POST; fresh proof resumes the same BLIND trial.

Start playback inside the cycle and press **LISTEN** or **BLIND**. With verified timing you can compare on the first pass. At a steady tempo, a fractional sample in the lap length does not interrupt comparison at each wrap. You do not need to approve each pass.

In Logic AU, if you insert a plug-in or change the pair during playback and see “Restart playback once to compare (POST)”, leave Cycle on, stop and play again. If AU shows “Cycle under 0.25 s: use a longer range to compare (POST)”, lengthen the range. If BLIND says “Restart playback once. Press END, then start BLIND again.”, follow that sequence. In an AAX host other than Pro Tools, switch looping off if you see “Loop Playback on: turn it off to compare (POST)”.

Initial comparison needs independent timing proof:

- VST3: the common content-clock profile measured in Studio Pro 8.1.2.113407, enabled for
  Studio One 6–7 and Studio Pro 8. REAPER uses the separate conditions above.
- Logic AU: continuous render stamps name the same content sample, and the difference between
  the contemporaneous PRE/POST render positions must equal their reported output presentation
  difference, including zero. This is restricted to the native `Logic Pro` executable with a
  readable version; the discovery measurements used 12.2. Missing, reversed or contradictory
  reports are refused. Other AU hosts retain the positive-difference and unique observed-loop
  rule. Initial VST3/AU mixed-clock pairs are not certified.
- AAX: the AddClock profile measured in Pro Tools Developer 26.4.0.5, granted to every Pro Tools
  build from 12.6 on, plus the documented sample-rate-specific maximum compensation bound
  (16,383 samples at 44.1/48 kHz, 32,767 at 88.2/96 kHz, 65,534 at 176.4/192 kHz). The loop must
  be longer than that bound. The bound is the only occurrence authority: a chain whose delay
  exceeds what Pro Tools compensates would pair a neighbouring lap, which no content check
  catches, so other builds are certified by the floor rather than measured. Pro Tools reports
  an insert's position compensated by the delay before it, so for that many samples after each
  wrap POST's position lies before the loop start; Hypha reads it as the previous lap's tail,
  which is the audio it carries. With an I/O insert in the chain, POST can run at the hardware
  buffer while Pro Tools names one position per engine chunk. Hypha fills in the positions the
  host did not report only after a chunk closes exactly: the engine clock advanced by one block
  length per callback, and the next position stepped by exactly those frames. The filled-in
  positions are not evidence on either side: K still comes from the host's own reports. A
  repeated position whose PPQ moved or is missing, or a new sample rate or clock report, ends
  this until a chunk closes again. Below such a buffer K can fall below zero, with PRE ahead of
  POST on the engine clock. In a loop that candidate must lie inside what PRE has already written,
  and no other lap may fit both the written range and the host's delay bound.

If proof stays unavailable for three seconds or the loop is too short, Hypha explains the condition and keeps POST
playing and leaves **END** available. It does not present LOOP-off or re-MATCH as the normal
workflow. The rules also allow ordinary **LISTEN → MATCH** playback followed by LOOP, while
retaining the fixed gain and selection at confirmed wraps. Short loops can accumulate real
playback time for **MATCH again**; Hypha does not duplicate recorded samples.

The approved MATCH gain and ceiling stay fixed during timing recovery. A stop, seek, latency
change, missing clock, callback gap or brief API expiry withholds only unverified PRE. Both LISTEN
and BLIND resume automatically after fresh timing and PCM proof. This is not a new level match.
State restore and pair, format or PRE-owner changes end the old authority. A failed or cancelled
rematch never discards the previous gain.

Some hosts hold POST's reported position at the loop start while delayed audio is still arriving.
That interval stays on POST until the occurrence is proven, not on unverified PRE. Native
full-frame tests cover initial entry, dynamic processing, clamped wraps and failure paths.
Real-host evidence belongs to its exact commit, host, format and configuration; it does not
certify every host, all transitions or signed retail AAX merely because a bundle builds.

While a session runs, **END** and **MENU** stay at every size; MENU includes any controls that
do not fit the footer. You can close Hypha or open another plug-in while comparing; reopening
Hypha shows the existing comparison, including the same BLIND assignment. MATCH accepts a request
before enough audio is available and completes on the processor, including while its editor is
closed. If lowering POST is needed, it still asks for approval when the editor is available.

- The line-up relies on every plug-in between PRE and POST reporting its latency correctly. Every
  two seconds of settled playback Hypha also compares the audio itself. Initial alignment and
  a changed clock mapping are checked every 100 ms using fresh, validated audio windows, and so is
  a settled position that a fresh window did not confirm (an effect that reports no delay was
  added while playing): PRE keeps playing where it is, the latest seconds are searched first, and
  **Delay unmeasured** shows from the first strong window elsewhere until two windows agree;
  **Aligning PRE** shows that this check is incomplete. An EQ and a limiter between PRE and POST
  usually still confirm it, bass-heavy passages included: the rest of the spectrum shows the
  position.

  Initial silence, a held tone, very heavy processing or outboard between PRE and POST
  may not confirm a read position: POST plays for at most one second
  of proven playback, then PRE plays where the clocks put it, as with alignment off, and the
  status line says **Delay unmeasured / Check delay compensation** until a
  later check confirms the position. Hypha also looks several seconds either way for a delay the
  DAW does not compensate, such as a linear-phase EQ at high oversampling: an early PRE found that
  way is read that much later, a late one is told as below. A later
  confirmed early PRE is still aligned through the usual fades. A confirmed late PRE cannot be
  read earlier, so it keeps playing where the clocks put it, and after three seconds the status
  line says so, for example **PRE 2.31 ms late / Check delay compensation**.

  When PRE is early, as with a
  plug-in between that under-reports its latency, Hypha reads the audition's PRE that much later
  and says so, for example **PRE 2.31 ms aligned**; the amount stays through seek, stop and loop (right after one, until enough new audio has
  passed for a correction of seconds, PRE plays where the clocks put it rather than POST; a
  correction of up to a second waits as POST, for at most one second in all however often you seek
  before PRE plays with it, then PRE plays where the clocks put it with **Delay unmeasured** until
  enough audio has passed) and follows a change. It also stays, in memory only, for later LISTEN and BLIND sessions and a new
  clock mapping with the same pair, format and PRE: when audio that confirms no position follows
  (a dense loop through outboard, for example), PRE plays with that amount after the first second
  and the status line says **Delay not re-measured** until new audio confirms a position. A
  further clock-mapping change after the wait budget is spent, before its answer has played,
  drops the retained correction and uses the proven clock position from that block. Two strong
  agreeing windows can align it again.

  This decision is the same for both anonymous BLIND sources.
  Only an actual change of K triggers this exception, not an alignment toggle or content recheck.
  It commits after clock, token and continuity checks; resending a retained correction cannot undo it. A
  different pair or format, a restored session, or a host that starts compensating that amount
  itself (the clock mapping moves by it) drops it.

  An amount PRE cannot serve yet (more than a
  second, right after a start) stays: PRE plays where the clocks put it with **Delay unmeasured**
  until enough audio has passed, then with that amount and **Delay not re-measured**. With **Align PRE automatically** off, or when PRE is late, the status line
  shows the difference instead (**PRE 2.31 ms early**, **late**). An intentional delay, reverb or
  heavy processing can look the same, and silence cannot establish a position. Repeated audio uses a check of each current block, with a short notice; a nonmatching block uses POST immediately.

  Only the
  audition's read position moves: the clock proof, MATCH, A, the meters and Record stay as they are.
- During a BLIND trial a new alignment waits until you switch to POST and the fade finishes.
  While PRE sounds, a seek, stop or timing interruption alone does not move it. When a delay
  changes during the trial (an effect that reports no delay was added while playing), both sources
  show **Delay unmeasured** until two windows agree and then **Delay changed: hear both sources**:
  PRE takes the new position while you listen to the other source. The line stays for either
  anonymous source until you switch and hear both at the new timing for half a second each.

  Continuing at PRE's former position does not count; an already earned REVEAL stays available.
  古い位置の音は聴いたことに数えません。切り替えて新しい位置で両方を0.5秒ずつ聴くと、この表示が消えます。
  すでに REVEAL を押せる状態なら、表示が出ていても押せます。
  After a seek or a
  restart, while PRE is still silent, the position may move to the newly confirmed one; both sources
  do this at the same block, so it does not show which one is PRE.
  When the clock mapping changes, an unverified correction uses POST until fresh content
  confirms the new read position, including when the previous correction was zero, for at most
  one second of proven playback; then PRE plays at its clock position plus the correction
  confirmed before (**Delay not re-measured**), or at its clock position alone if there was none.
  A correction confirmed before that PRE cannot serve yet (more than a second, right after a
  start) waits: PRE plays at its clock position and both sources show **Delay unmeasured** until
  enough audio has passed; then both show **Delay not re-measured**, and PRE takes that amount the
  next time you switch away from it.

  A publication
  collision alone keeps the trial's fixed read position. Recheck guidance is the same for both
  anonymous sources; hearing substitute POST does not count as hearing either of the anonymous sources.
  PRE then returns with the same selection and approved gain;
  no samples at the old, invalid position are used for a fade.
- If a strong, unambiguous content offset changes to a difference Hypha cannot align, or shows
  that PRE is late, PRE keeps playing at its clock position and the comparison continues; the
  audio estimate alone never switches you to POST. After three seconds the status line shows the
  measured amount and asks to check chain delay and DAW compensation. In BLIND the words are the
  same for both sources, and RESULT says by how much PRE may have been off. Two fresh estimates
  back at the original baseline clear the notice; stopping and restarting also resets it. Weak
  peaks caused by processing do not create a notice, and do not keep one: after one second of
  playback without a strong estimate that still shows the change, it ends. A late PRE under
  0.25 ms is not treated as a delay and plays as it is. A bass-heavy window that the chain has
  changed is judged by the same strong peak; when that peak is weak, the window is skipped rather
  than counted as doubt.
- While Pro Tools reports delay compensation off, POST plays. Enable compensation to resume
  automatically. A brief interruption is quiet; a condition lasting three seconds gets guidance.
- If the chosen PRE is one channel of a multi-mono plug-in in Pro Tools, LISTEN does not start
  and the status line says so.
- Right after a seek or a new start, you hear POST for about the latency of the chain plus a few
  blocks while Hypha confirms the line-up.
- Silence does not require a new MATCH. PRE returns automatically when independent timing
  evidence still establishes continuity. If the DAW leaves an unexplained clock or callback gap,
  Hypha uses POST while proving new timing, then returns automatically.
  An inactive meter alone cannot distinguish silence from host suspension or bypass.
- If you change a plug-in setting that changes its latency (look-ahead, oversampling, linear
  phase) while comparing, PRE can be misaligned for a moment right after the change: a few audio
  blocks (measured at up to four blocks, 171 ms at 2048 samples).
- PRE follows the exact occurrence of audio currently reaching POST, not just the displayed
  playhead or the newest PRE block. A previous-pass occurrence is valid only when the delayed
  POST audio actually belongs to that pass and the timing proof uniquely identifies it.
- As in Reference, a stop or a seek does not deselect PRE: it waits and returns by itself.
