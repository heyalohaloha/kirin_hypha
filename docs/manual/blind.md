# BLIND: compare without showing source names

BLIND plays PRE and POST as two anonymous sources at a fixed matched level during live playback.
Switch SOURCE 1 and SOURCE 2, then REVEAL shows which was PRE. An optional preference trial lets
you choose the side you prefer over several rounds. No Kirin OS is required.

[Back to the README](../../README.md#the-full-manual)

**日本語：** **BLIND** を開き、DAWを再生したまま **SOURCE 1／SOURCE 2** の両方を聴きます。**REVEAL** は割り当てを表示する操作で、保存ではありません。
結果を画像で残す場合は、**END** の前に **SAVE IMAGE** でプレビューを開き、**SAVE** で保存先を確定します。

**BLIND** is a live blind comparison, without Capture or rewinding. Press BLIND, keep the DAW
playing, and Hypha prepares a fixed level match. Switch **SOURCE 1 / SOURCE 2** as often as needed.
With **ROUNDS → 1**, once both have actually sounded, **REVEAL** shows the PRE/POST assignment
in one click, without a question or another playback. You can keep switching after reveal, or
press **END**. This is the existing BLIND flow.

![PRE/POST Blind after REVEAL: SOURCE 1 was POST and SOURCE 2 was PRE; switching continues until END](../media/readme/blind_result.jpg)

You can start on the first pass of a cycle once timing is verified. See [loop playback in LISTEN and BLIND](live_compare.md).

## Preference rounds

Choose **ROUNDS 1× / 5× / 10×** near REVEAL in the BLIND screen. **1** is the default and keeps
the existing comparison without a question. MENU offers the same **ROUNDS** setting and stays in
sync with the screen. At small sizes where the screen control cannot fit legibly, use MENU
before starting **BLIND**.
You can change the count before the first answer while the controls are available. The count is locked during preparation and after an answer or reveal. After an answer, the control
shows progress such as **Round 3 of 5** and cannot be changed; you can choose again for the next trial.

With **5** or **10** selected, BLIND asks **Which do you prefer?** (**どちらが好みですか？** in Japanese) in both PRE/POST and A/B comparisons. After both sources have
actually sounded in the current round, choose **1** or **2**. An interval where a substitute
source played does not count as hearing the requested source.

The counter shows the current round, such as **Round 3 of 5**. Each answer starts a new, independently
randomized hidden assignment, while the matched gain and approval stay fixed. Hearing marks start
over for each round. The source number you have selected stays the same, but its hidden assignment
may change. If a random assignment cannot be prepared, Hypha stops rather than using a predictable one.

To use **REVEAL** before finishing all the rounds, answer at least once and then hear both sources
in the current round. Hearing both sources in an earlier round is not enough. The current round
does not need an answer: only answered rounds count, and an unanswered round's source names
stay hidden in the result and saved image. After the final answer, Hypha invites you to use
**REVEAL** when it is available; it does not reveal automatically.

5回・10回モードでは、**1回以上回答し、今の両方を聴くと結果を表示できます**。前の回で両方を聴いていても、
新しい回ではその回の両方を聴きます。今の回に回答しなくても **REVEAL** できます。集計は回答済みの回だけで、
未回答の回の音源名は結果や保存画像に表示しません。最終回答のあとも結果は自動で表示されません。

After **REVEAL**, the result identifies the anonymous sources and shows the number of votes for
each role (PRE/POST or A/B), including equal counts. The result text is available in English and
Japanese; the main controls, including **REVEAL** and **END**, keep their English labels.
If timing changes during a live round before you answer, listen to both sources again before voting.
After completing the planned five or ten answered rounds, except when the percentage rounds to 100%, it also reports how often a preference at least this uneven would
occur when choosing independently at random, using a two-sided binomial calculation. Early or interrupted results show the answered counts only. This describes the
choices. It does not grade the listener, it is not an ABX identification test, and it does not prove better sound.

Preference answers and hidden assignments remain in memory for the current trial, also while the
window is closed. Reopening shows the same round or **BLIND RESULT**; use **SAVE IMAGE** to open the save sheet
again from that result. END,
restoring saved plug-in state, or changing the pair, format or owner clears them; restoring state does
not resume a trial. Answers are not automatically written to disk, learned from, or used to change audio.
The round-count setting is remembered separately. A previous GUESS-on setting is read as five rounds
when no new preference setting has been saved.

The result shows the approved level adjustment applied to each source, including a one-round comparison. This line is not included in the saved image.

## Save an image

On the RESULT, **SAVE IMAGE** opens the image preview. That alone does not write a file. Name each source, up to
16 characters; an empty name uses PRE and POST (A and B in A/B). Choose **SAVE**, then confirm the destination
to write a 1080 × 1080 PNG. Returning from the preview or canceling the location chooser is not an export.
The source names are remembered separately from the image file.
The image shows the source assignment, the preference count and random-choice proportion when
available, and the RESULT's existing notes, in the screen language. Saving the image is an explicit
export of that summary, not an automatic record of individual answers. Without a substitute-audio or timing note it ends with **One blind listen
at matched level.** for one answer, or **N blind rounds at matched level.** for two or more answers
(it counts answers, not the planned rounds). With such a note, it states only the listening count, followed by the
Hypha address. Song and track names are not collected automatically. When saving fails, the reason
stays on the screen.

## Level matching

For live PRE/POST comparisons, **MENU → MATCH SPAN** affects LISTEN only. With
**LISTEN → MATCH → BLIND**, BLIND reuses a valid, fully applied LISTEN match from either
**LAST 4 s** (the default) or **ALL PLAYED**. The gain, true-peak ceiling and any approved
attenuation carry over as one match; AUTO stops. BLIND does not collect **ALL PLAYED** audio.
When you start BLIND directly, turn MATCH off, or have only **TP LIMIT**, BLIND prepares a
match from its usual recent window. The span setting does not change A/B or Reference MATCH.

BLIND matches by raising the quieter source, as long as it stays under the ceiling (the larger of
−1 dBTP and the measured true peaks). When raising it would peak above the ceiling, already at MATCH
or later in the song, BLIND matches on the quieter side instead: the raised source returns to its
own level and the louder one is lowered by the same amount, without a question. From that block on
the two sources stay matched, and the louder source never stands in for the raised one. The line
under the buttons then says why both are quieter and what END gives back, for example
**Lowered 2.0 dB to avoid clipping; END restores it**.
END ends the entire comparison, not a return to matched LISTEN. Any rise is shown before pressing
END and returns within half a second, at once while the DAW is stopped. Closing the window alone never raises the level.
A realtime bounce or export while BLIND is on records the source you hear, so press END first.
If restoring state leaves POST attenuated, use the displayed **RETURN +x dB** before
starting a new LISTEN or BLIND session. Only a still-active session can carry its own approved
attenuation into BLIND. If you see “MATCH over 24 dB. END, then check levels”, press **END** before checking the levels of both sources.

Live Blind compares different moments within one continuous playback; it does not claim identical
sample ranges, an ABX identification test, or proof of better sound. A confirmed loop may continue
the same trial across timing interruptions. Each unverified block plays POST, and fresh proof
returns to the same hidden assignment without END or reselection. If POST plays instead of PRE for at least 25 ms
in one stretch, **REVEAL** shows the reason. Separate short intervals do not add up. An audio estimate that PRE
is late or has jumped never switches a source to POST: PRE keeps its clock position, a notice that
lasts three seconds reads the same for both sources, and RESULT says by how much PRE may have been
off, after any note about POST, even while the notice is still up. If no position is measured within the first second, PRE plays at
its clock position and the same line, **Delay unmeasured / Check delay compensation**, appears for
both sources. When an earlier LISTEN or BLIND with the same pair and format confirmed a correction,
PRE plays with it instead and both sources show **Delay not re-measured**. When seeks keep PRE from
reaching a correction of up to a second, POST stands in for at most one second in all, whatever the
reason PRE was not playing; these waits and lines come at the same time whichever source is selected.
Then PRE plays at its clock position with **Delay unmeasured** until it
can. When a delay changes during a trial, both sources show **Delay changed: hear both sources**
until you have switched sources and listened to each at the new timing for half a second. The
former PRE position can still sound until you switch away; it does not count as newly heard.
The notice itself does not disable REVEAL. In a preference trial, REVEAL still needs valid listening
in the current round; if that no longer counts, listen to both sources again. A correction the host starts
compensating itself is dropped. Source buttons still show your selection.

遅延が変わったらSOURCEを切り替え、新しい位置で両方を0.5秒ずつ聴くと、この表示が消えます。
切り替える前に鳴った古い位置の音は、聴いたことに数えません。案内が出るだけで **REVEAL** が無効になるわけではありませんが、
5回・10回モードで今の回の試聴が無効になった場合は、両方を聴き直します。

Restoring plug-in state also cancels the old trial and MATCH, even if the same PRE pair is restored.
Existing attenuation stays held; an END already requested continues to actual normal level.
An interrupted LISTEN is explained once in the footer; at normal output level that notice clears
after three seconds. Pairing PRE or reopening saved settings alone does not show a listening warning.
The notice describes the detected condition, not an inferred fault in another plug-in.
Initial calibration and level preparation are quiet. LISTEN, MATCH and BLIND accept the request
and use fresh, complete evidence when ready. Short recovery has no WAIT, HELD or checking notice.
After three seconds without usable evidence, a brief reason and recovery action appear. END and
any held attenuation keep their existing explicit level-return controls.

Meters, names and gain details stay hidden until the comparison ends.

The header groups **TRACK**, **2MIX** and **REFERENCE** in that order. TRACK and 2MIX select
the measurement context directly. Blind inherits it when opened and keeps any override within that comparison.
**2MIX** identifies a mix or master bus and uses continuous active sections for Gain Match.
**TRACK** identifies an individual track and uses short or sparse event energy.
Hypha never infers or changes this choice from channel count, names, routing, or signal level.

Reference Version Blind is a separate whole-song
comparison between live DAW A and a measured, acoustically matched Version V from Kirin OS, shown on
the same screen as BLIND.
Hypha listens to four seconds of A to set the level; that is not the loudness of the whole song.

This description is not proof of live audition in every host. In your DAW, hear both sources and confirm the return to normal output.

この手順は、全部の DAW で実際に聴ける証明ではありません。使う DAW で両方の音を聴き、通常の出力に戻ることを確かめます。

When **ALIGN OFF** appears, press it to turn automatic alignment off. In the image preview, press **BACK** to return to the result without saving.
