# What each view shows

The pages LEVEL, TIME (HISTORY, RUN, SHARP, LIVE), FREQ and SPACE, and the chain time
between PRE and POST. Each section says what the page shows and how PRE/POST differences are
timed, including which clock each host supplies.

[Back to the README](../../README.md#the-full-manual)

## LEVEL — loudness, peak, dynamics, and meaningful history

LEVEL keeps immediate loudness and dynamics facts above fixed-scale history. The large view adds M,
S, I, five supporting facts, and L/R meters without changing the compact measurement definitions.

At 600×400 and above, drag the line at the top of the graph up for more graph space or down for more room for the readings.
When you release the line, it settles at a nearby position that fits the readings. Drag the line all the way up to select Largest graph.
Larger graph, the default, puts the readings in one row above the graph. For a 2MIX these are M, S, I, PSR, TP, MAX TP, PLR and LRA.

While LEVEL is open, MENU → LEVEL layout offers Larger numbers, Standard, Larger graph and Largest graph.
With the line focused, press Up for more graph space or Down for more room for the readings, one layout at a time.
Double-click the line to return to the default, Larger graph. At 200%, Standard and Larger numbers have the same height. Drag down past Standard to select Larger numbers.

The readings stay visible and the measurements stay the same. Saving and reopening the project restores the position you chose. A new instance opens at the last position you selected.

The comparison meter faces use a dedicated background for each layout. PRE shows one central dial.
POST shows two dials: PRE on the left, POST on the right. These are comparison faces, not a change
to the Hybrid VU's left/right channel layout. When PRE and POST timing cannot be verified, the
difference history leaves a gap rather than drawing a comparison; the POST reading remains available.

Both supporting rows read PSR, TP, MAX TP, then I for a track or PLR for the mix, then LRA. TRACK
reads CREST large and 2MIX reads I large. PSR is the highest True Peak minus LUFS-S, both over the same 3 seconds. True Peak, LUFS-S and PSR are rounded independently. The difference between the displayed True Peak and LUFS-S can therefore differ from the displayed PSR by 0.1.
The reading is absent before three seconds or when the window is invalid, or when the True Peak of those three seconds is at or below −100 dBTP. PLR instead uses MAX TP minus LUFS-I over the measured Meter Session since reset; it is not the same short window.
When a sound starts or stops abruptly, the 4x True Peak reading can be up to about 0.1 dB lower than ideal interpolation.
Other tools may use sample peaks or a different window, so compare definitions as well as values. Under it,
**SONG** is one figure for the whole song since the Meter Session reset: the PSR of its loudest qualified 3 s short-term window. It reads the song at its loudest part, so a quiet intro does
not raise it and a loud part that stops suddenly does not pull it down. Reset Meter Session starts it again.
PSR now uses true peaks in the same 3 s window as LUFS-S (2026-12-23).
Values may differ from Hypha 1.1.59, which used a shorter sample-peak window.

The footer at 150% and above distinguishes LIVE, HOLD, WAITING and BYPASSED; at 100% and 125% the
folded strip shows only the short states (WAITING, BYPASSED, FORMAT HELD). Notifications stay
in that established bottom status area, without covering the graphs or L/R meters. Longer text
is abbreviated to the available width; click the notice to read its full details. The loaded
version remains in the information menu, not in the narrow status rail.

At 600×400 and above, click a LEVEL history point to hold the display while measurement continues.
`< TP` / `TP >` select adjacent excursions above −1 dBTP; `LIVE`, shown only while a point is held, resumes scrolling without resetting
measurements. Only TP strictly above 0 dBTP receives strong local glow, always at its measured height.
`COPY` copies the selected TP and approximate host-clock window endpoint. `HOST ~` does not promise
project-timeline coordinates or an exact peak sample: the history does not tell project
time from render time. An unavailable host position is shown as `ELAPSED`, never invented as a DAW position.

### Reopening a project from 1.1.59

**Saved MEASURE view is missing or invalid. Showing the default.** means that the saved measurement page selection is absent or could not be read. Showing the default page does not start measurement.

If a state was copied from a different instance into a running POST and the old PRE did not
carry over, the connection menu says **Choose PRE for this restored project or preset.** Reopening the same
project, or explicitly unpairing, is not this case. The notices do not say that old audio,
Reference files, or previously saved Record files were moved or restored.

## Chain time between PRE and POST

POST's information menu (click the **POST HYPHA** title) shows how long the plug-ins between PRE and POST took per audio block:
typical and peak milliseconds and their share of the block's own length. It is elapsed time, not
CPU usage, and only blocks in which PRE demonstrably ran just before POST on the same thread count;
otherwise the menu gives the reason. **Show in the footer** keeps the typical / peak share in view as
`CHAIN LOAD 31% / 70%` (at 100% and 125% in the bottom strip), highlighted when a block took longer
than its own length. It is off until turned on and applies to every POST.

The **PRE to POST time** row in MEASURE opens the detail titled **PRE to POST time**. Its P50 and P99 are the median and 99th-percentile elapsed times across the standard 200 intervals. If the display says Longest instead, it shows the maximum observed interval. Milliseconds are elapsed time; percentages are shares of one audio block’s time budget, not the computer’s total CPU usage, nor the CPU load of a plug-in. The **CHAIN LOAD** footer is a separate live display.

### MEASURE: choose the kind of result first

**POST → MEASURE → SOUND** compares audio already passing through PRE and POST. Play the same
section through both; the 400 ms reading requires a matched interval. It does not generate a signal.
If a plug-in between PRE and POST reports its delay incorrectly, differences between instantaneous PRE and POST values will compare misaligned positions.
**SIGNAL** and **AUTO** use test signals when the
current host, PRE/POST pair, stopped audio processing and output are ready. Check that the master meter is silent. Follow the prompts, beginning with **Check −60 dBFS**, and press **Start measurement** when shown. If the confirmation button is disabled, keep playback stopped and read the reason. Do not render or change routing while a measurement still owns the output.

A saved SOUND or SIGNAL document is separate from the live reading. AUTO also offers a companion CSV;
the measurement document, not the CSV, is what Kirin OS can open. After saving, choose **Open in
Kirin OS** or use **Lens → Hypha → Open MEASURE result** in a compatible Kirin OS installation.
Confirm that Kirin OS reads the same file. A lower bound and a finished metric are different.

**日本語：** SOUNDは再生中のPREとPOSTで同じ400 msを比べます。間のプラグインが遅延を正しく申告していない時、瞬間の値の PRE と POST の差は、ずれた位置どうしの差になります。AUTO・SIGNALは停止した状態で、
経路と測定の準備が整ってから開始します。保存後は「Kirin OS で開く」、または「Lens → Hypha →
MEASURE結果を開く」から .hyphameasure を選びます。AUTOのCSVは表計算用です。

## TIME — what happened and when

TIME directly selects **HISTORY**, **RUN** (absolute facts grouped by playback run within the
selected history; a stop, a jump or a silence of 3 s or more starts a new row, and a row's length
includes about 3 s after the last sound; the newest run (*) is shown large at the top with its
M maximum in LUFS as the main value, and earlier runs follow, newest first), signed **SHARP**, or three absolute
**LIVE** facts. Only the selected optional analyzer runs.

![TIME HISTORY: M, S and True Peak over 30 seconds, with PSR below](../media/readme/time.jpg)

This picture is from an earlier version. The current screen does not show the PLR and CORR it contains; read PLR on LEVEL and CORR on SPACE.

S is the thick line and M a thinner, fainter line of the same colour (M is not drawn at 100%). The colour is gold for POST, grey-beige for PRE and cyan for Δ. True Peak is an ivory line, the highest value of the last 3 seconds. POST and PRE also show a −1 dBTP line, with a small triangle where the trace starts to go over it.

TIME's PSR has its own target and cutoff: it automatically shows Δ for a selected pair, while the
main POST/Δ choice still controls M, S and True Peak. A comparison that is waiting or expired
keeps the Δ label and its reason. It does not silently become POST. Current values expire from the
original 100 ms slot's completion: absolute readings last 400 ms. Matched LEVEL/TIME readings
remain active for less than 1 s while the same pair, source spans and clock run continue, and
while the local timeline lag is also less than 1 s. Polls and rejoins do not renew this deadline.
Seek, loop wrap, stop/pause, run, pair, authority or layout changes retire the comparison immediately.
FREQ uses its own spectrum freshness; LEVEL warming or delayed measurement does not hide its
Δ legend or MARK. Pair rejection reasons still appear in FREQ. A stopped POST keeps its selected PRE and reports
that comparison is stopped; it does not ask you to select the same PRE again. A PRE that stops
while POST continues is shown as inactive. Clearing the selection still reports no matching PRE.
After a playback boundary, current Δ requires a complete, continuous aperture on both sides:
400 ms for M, TP and LEVEL CREST, and 3 s for S and PSR. These LEVEL and TIME
readings also work when the DAW omits its optional presentation-latency report.
Absolute POST observations and Session statistics continue independently. A cumulative PLR
without equivalent prefix proof stays unavailable in Δ.
The TIME history range includes its two selected endpoints when retained observations are available.
Where a retained point covers several observations, the M and S values of POST or PRE are
energy averages. Δ values and PSR are arithmetic means. Neither is a new
integrated-loudness measurement. Missing observations are not zero. A retained peak
remains the maximum of its bucket, even when the mean is quieter.

PSR is supplementary: its `Δ −3.3 dB` or `POST 10.1 dB` reading uses a small, regular-weight
font and secondary colour, with no equation beside it. M, S and TP remain the main readings.

After stopping, open **POST → LEVEL**. I and LRA cover the audio processed since the last
Meter Session reset. LRA appears once 60 seconds of audio in total have been measured since the reset. Stopping earlier keeps “—”; playing on adds only the missing time.
**Preparing** is not a result, and a dash is not zero.

MAX TP is the highest true peak since reset. If a final portion still needs analysis, MAX TP
includes it only when the DAW confirms the stop and Hypha has checked the peak of that same
run's ending. Otherwise `≥` marks a lower bound, or a dash shows that a value is unavailable.
An exact MAX TP does not complete I or LRA. PLR is unavailable while analysis is pending.
[日本語](watched_level_after_stop.ja.md)

The current M/S readings and their update timing are separate. Reset clears the session; pause
retains its coverage. Capture makes a PNG of what is displayed.
RUN, SHARP and LIVE images can be attached to a Work. When an image cannot be attached, as with
TIME HISTORY / PSR, Hypha says so and offers to save the same PNG on this computer.
Saving over an existing PNG replaces it with the complete new image; it does not append a second
image. A failed write reports failure and preserves the previous file.

## FREQ — where the chain changed

AU FREQ Δ uses the same PRE/POST timing proof as LISTEN, in a separate render coordinate.
Certified Studio One / Studio Pro VST3 content clocks also use that proof. REAPER VST3
uses its certified, PDC-compensated project positions directly for measurement, without adding output latency. Complete matching windows from
the current run are required, and loss of proof clears the difference until fresh data is ready.
Other VST3 hosts retain their presentation-coordinate or project-timeline path, including FREQ
without an output-latency report; that path does not independently prove PDC content alignment.
If an uncertified VST3 host compensates the project position for a delayed insert and also
includes that same delay in PRE's output-latency report, the delay can be counted twice.
Hypha can then compare different parts of the audio and show a false Δ. Differences across a
delayed insert have not been verified in uncertified VST3 hosts.
The certified or checked host paths are Pro Tools AAX, Logic AU, Studio One 6–7 / Studio Pro 8
VST3, and REAPER VST3. The version policy and timing requirements below still apply;
this list does not mean every version or configuration has been tested.
The Studio Pro checks above were made on macOS and on Windows.
Mixed clock kinds are never compared. Missing latency is never treated as reported zero latency.

The cyan **Δ (POST − PRE)** curve is the primary view. PRE and POST remain visible as references.
Choose LR, MID, or SIDE; click a frequency to keep its exact six-second **Focus Trail**; use **MARK**
to retain one temporary full-spectrum reference. While it is held, “MARK” joins the line names at the top left of the graph (at 100%, the top right; the top left while you point at a frequency). The display scale is ±24 dB.

## SHARP — how perceptual brightness changed over time

![TIME SHARP: six seconds of the signed Sharpness difference](../media/readme/sharp.jpg)

SHARP shows six seconds of signed **Δ SHARPNESS** in acum; without a paired PRE it shows POST's own
Sharpness. It reports observation only: no target, warning colour, score, or recommendation.

SHARP differences and PSB differences use verified PRE/POST timing in AU, AAX and certified
Studio One / Studio Pro VST3. REAPER VST3 also supports SHARP Δ and PSB Δ using
its compensated project positions (K = 0). At a loop wrap or position change, it discards the
previous analysis window and waits for complete matching windows. Other VST3 hosts retain their
output-presentation-latency requirement.
Start inside the cycle. Differences are available on the first pass once timing and both measurement windows are confirmed. At a steady tempo, fractional sample lengths need no action at each wrap. For TIME history, wait for fresh windows after the wrap.

AU needs an independent host project timeline as well as the render timestamp. Logic AU
uses a common render coordinate only when the same callback also confirms the PRE−POST output
presentation-latency difference (including zero). This permits FREQ Δ, SHARP Δ, PSB Δ, LISTEN
and BLIND during Cycle. Project positions do not select a cycle occurrence: Logic can wrap
inside a block and move project time by one sample during pre-roll. Other AU hosts retain their
linear proof and positive-difference, observed-loop rule. With Cycle off, Logic also retains
project-based linear calibration when presentation reports are unavailable. An unproven AU pair waits; render time
alone never establishes alignment. During Cycle, an unverified AU pair shows **Restart playback
once to compare** in FREQ Δ, SHARP Δ and PSB Δ. LISTEN keeps POST playing with the same guidance,
and BLIND keeps its selection. Restart playback with Cycle on. If AU shows **Cycle under 0.25 s: use a longer range to compare**, lengthen the range. If BLIND asks for END, press it and start BLIND again. Playing outside the range works as with Cycle off. Proven cycles remain available. LIVE, POST-only Sharpness and absolute PSB also accept the
project timeline or a local render clock, so they do not need an output-latency report; in AAX they
always use the project timeline.
Pro Tools AAX feeds SHARP through the Native engine clock. The difference uses the same PRE/POST
timing proof that LISTEN uses to play PRE: every Pro Tools build from 12.6 on proves it within the
documented delay-compensation bound, including an initial loop (the proof itself was measured in
Pro Tools Developer 26.4.0.5; other builds are certified by that floor, not measured). An AAX host
that is not Pro Tools proves it only during linear playback, so while Loop Playback loops a
selection there the view says **Loop Playback on: turn it off to compare**. After a start, seek,
stop/play, temporary clock gap, disabled delay compensation or another audition taking output,
affected views show **PREPARING ANALYSIS** until fresh proof and measurements are ready. Missing
latency is never assumed to be zero.

| Clock supplied by the host | LIVE / POST Sharpness / absolute PSB | SHARP Δ / PSB Δ |
|---|---|---|
| Certified Studio One 6–7 / Studio Pro 8 VST3 content clock | Available | Requires the existing LISTEN timing proof |
| AU render clock with independent host project timeline | Available | Requires linear or presentation-latency loop proof |
| Other VST3 output-presentation clock | Available | Requires a matching PRE; content alignment is not independently proven |
| REAPER VST3 compensated project timeline (all readable versions) | Available | Available; complete matching windows, PDC required. [LISTEN / BLIND conditions](live_compare.md#reaper-listen-timing) |
| Other project timelines without an output-latency report | Available | Unavailable |
| Local render clock | Available | Unavailable |
| AAX Native engine clock, Pro Tools 12.6 or later | Project timeline | Requires the existing PRE/POST timing proof (linear or bounded initial loop) |
| AAX Native engine clock, another AAX host | Project timeline | Requires the linear PRE/POST timing proof; waits while a selection loops |

REAPER differences rely on the host keeping project positions compensated for the audio. A reported
position or latency change clears the old windows immediately. If audio latency changes while all
clock reports stay unchanged, a brief false difference cannot be detected from those reports alone;
see the [measured REAPER conditions](live_compare.md#reaper-listen-timing). Plug-ins must report their latency and the host must compensate it.
The REAPER certificate covers all versions: the native executable must be named `REAPER` or `reaper`,
and its non-empty version string must start with an ASCII digit. Missing or unreadable versions,
other executable names and other formats receive no REAPER certificate. FREQ already relies on
compensated project positions across REAPER versions; SHARP and PSB use the same assumption.
Real-host checks used REAPER 7.71: FREQ, SHARP and PSB differences were zero during normal playback,
loops and latency changes during playback. This does not claim testing every version.

This table describes the analysis clock gate. It does not replace acceptance tests in each host.

SHARP Δ and PSB Δ follow the clock table above. AU, AAX and certified Studio One / Studio Pro VST3 wait
for fresh pair proof. REAPER VST3 uses its measurement-only project certificate. Other VST3
hosts without output latency show a fixed
unavailable reason. LIVE, POST-only Sharpness and absolute PSB use the available local clock without this
requirement.
Switching views retires the previous view's missing-latency flag. Format support alone does not
prove PRE/POST timing alignment.

## LIVE — three absolute POST facts on one timeline

![TIME LIVE: LUFS-M, recent True Peak and Sharpness on one six-second timeline](../media/readme/live.jpg)

LIVE overlays POST **LUFS-M**, **recent True Peak**, and **SHARPNESS** on one six-second time axis.
Each metric keeps an independent fixed scale, and the current values update at a readable rate.

## SPACE — stereo distribution, and what the mono sum keeps

SPACE draws a fine stereo trace from the latest **80 ms** of this instance's original input,
with a **60 Hz** display refresh. Vertical motion is sound shared by the channels; horizontal
motion is their difference. As on a common vectorscope, sound only on the left runs toward the upper
left and sound only on the right toward the upper right. The plot glows brighter where samples gather and where they are newer,
without MID/SIDE labels or a FIELD badge. Point at it for a one-line explanation, in either language.

The display tap runs only while SPACE is visible, on PRE and POST alike. It publishes each audio
block without waiting for the 100 ms meter publication, clears on seek, stop, bypass, offline
render or a callback gap, and resumes with fresh input. AU render-clock jumps and Reset also start
a fresh trace when transport information is unavailable. Restoring a minimised native window resumes
SPACE automatically. Mono input leaves the stereo plot empty and keeps its mono reason visible.
The dark frame and background stay fixed.
AAX split callbacks retain the full trace after the engine clock and an exact project-position
step verify their chunk. Seeks, Reset and missing clocks discard that proof and recover automatically;
Previously saved Record files retain their original host positions.

**BAL and CORR still use the same three-second statistics.** The public FIELD remains the same
25×25, three-second density; saved Record files, Capture's measured density, saved state and the values
sent to Kirin OS are unchanged. The fast trace is display-only, uses a preallocated lock-free
copy, and never changes the audio or the measured facts. SPACE stays absolute: Hypha does not
invent PRE/POST subtraction for correlation or the stereo field.

BAL names the louder side and how much louder it is, for example `L +1.1 dB`. The stereo plot
enlarges quiet material so that the shape fills most of the frame; direction and shape are not
changed, and the size moves only in 3 dB steps.

At the largest editor it also shows **MONO**, beside the full-height scatter and under BAL and
CORR: how much of each third-octave band survives being summed to mono. A single correlation figure summarizes the whole signal. Stereo issues may occur in a bass note, a widened band, or channels out of phase at certain frequencies. MONO identifies the band and magnitude.

Mid and Side are built in the time domain before the transform, so a phase cancellation is already
in the magnitude and the figure is what the band actually loses, not a width estimate.

Identical channels read 0 dB and a hard-panned source exactly -3.01 dB, and those two are the ends
of one range: while a band's channels share polarity, its reading cannot fall below -3.01 dB,
however wide the band is. A reading past -3.01 dB means the channels are partly opposed there, and
a band that cancels outright falls to the floor. The scale is split on that: the top half carries
0..-6 dB, which is every same-polarity reading and the margin around it, and the bottom half
-6..-24 dB, which is cancellation. A band with nothing to measure breaks the line rather than being
drawn at 0 dB, which is the one reading that means the band loses nothing. Bands so low that one observation
holds fewer than three cycles are approximate, so their line and fill are drawn a little fainter.

When playback stops, the curve is taken away with the current values. Per-band history is not written to
the TIME history or to Record.

MONO is measured on both PRE and POST, so the two can be compared by switching between the
plug-ins. It adds no analyzer, consumes no analysis slot, and runs whether or not SPACE is open.

Up to eight optional analyzers may stay active, for example one on the 2MIX and others on working
tracks. When all slots are busy, the next one shows ANALYSIS IN USE and starts by itself once another
view switches to LEVEL or closes. Switching between analysis views does not free a slot.
