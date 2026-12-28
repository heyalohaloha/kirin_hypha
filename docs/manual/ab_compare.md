# A/B: compare two processors

A/B compares two processors on one track placed as PRE1 → A → PRE2 → B → POST; a hardware insert
can be A or B. LISTEN, MATCH, AUTO and BLIND then compare A and B at matched level, and END returns
to the normal chain.

[Back to the README](../../README.md#the-full-manual)

Place **PRE1 → A → PRE2 → B → POST** on one mono or stereo track. A hardware insert can sit in **A or B**.
As with LIVE, neither PRE may be an AAX multi-mono instance; insert it as stereo instead.
On POST, press **A/B**, select PRE2, check the diagram, then explicitly choose **START A/B**. Selecting PRE2 or viewing the diagram does not start A/B. During comparison, PRE2 sends the
original input to B while continuing to share A's output with POST. POST's usual LISTEN, MATCH,
AUTO and BLIND controls compare **A** and **B** at the matched level. **END** returns to A→B.
The normal PRE1 pair is retained; reopening a saved session does not restart A/B. A/B itself does not create a result file.
A [BLIND result image](blind.md#save-an-image) is a separate export.

**日本語：** 1本のトラックに **PRE1 → A → PRE2 → B → POST** の順で配置します。POSTの **A/B** からPRE2を選び、配置図を確認して **START A/B** を押します。
図を見ただけでは始まりません。**END** のあと、通常のA→B経路に戻っていることを音で確認します。
REFERENCEの **A／B** はこの配置で始める **START A/B** とは別です。

The diagram is a placement confirmation, not automatic routing detection. Different track names
are shown as a hint. In another arrangement, the sound can change during comparison. When timing
or the replacement range cannot be confirmed, the actual chain output is used temporarily;
BLIND keeps its assignment and resumes automatically. That interval is not counted as B heard.
In A/B, **ROUNDS → 5 / 10** asks **Which do you prefer?**, just as in
PRE/POST BLIND. Each round independently hides A and B behind SOURCE 1 and SOURCE 2. The default **1** keeps
the existing BLIND flow without a question. The screen and MENU share the same count; use MENU
before starting **BLIND** at small sizes where the screen switch does not fit. Change it before the first answer, not during
a partially answered trial. To use REVEAL early, answer at least once and hear both sources in the
current round. You can leave that round unanswered. REVEAL summarizes only the answered choices;
Details shows the round-by-round choices
without unavailable measurement values. SAVE IMAGE uses A and B as the default source names and
includes the preference summary, not Details ([Preference rounds](blind.md#preference-rounds)).
An A that arrives later than B, or whose position the audio cannot confirm, plays as it is and the
footer says so; comparison continues. When an earlier A/B of the same chosen source confirmed how early A
was, and the host reports the same latencies, insert chain and delay compensation, the next start of
that source plays A with that amount and says **Delay not re-measured** until the audio confirms
it again. After a change in those, or with another source, the delay is checked again; when the host
starts compensating that amount itself, it is dropped. When seeks keep A from reaching such an
amount, B stands in for at most one second in all; then A plays at its clock position with
**Delay unmeasured** until it can.
Normal measurement and capture are suspended during A/B. Stop any active recording before starting.
After END, B first has to play out the comparison input. The four seconds of settling playback
start **after** the current chain proves that input has passed B, not four seconds after pressing END.
If that proof is still missing ten seconds after END, the meters can start a new measurement window
even while the DAW is stopped. The ten-second deadline does **not** prove the remaining comparison
audio has cleared. PRE alignment still waits until the chain verifies that audio has drained and
four seconds of normal playback have settled.

A LISTEN, BLIND, V, C or B requested during the return starts when the return is ready. A LISTEN
or BLIND started before B fully clears does not use that audio to measure PRE alignment: PRE plays
at its clock position or with the amount confirmed before. The status line says **Delay unmeasured**
or **Delay not re-measured** until the remaining comparison audio has cleared.

Hardware and effects with feedback or long tails retain their own history when their input
changes. A/B does not reset them. Allow the effect to settle before judging it or exporting;
an immediate offline render can include that retained history.
A realtime bounce or export while A/B is on records what you hear, so press END first.

If you see “Track names differ. Check A/B placement”, check the order PRE1, A, PRE2, B, POST and the selected PRE2. For “A/B not started. Open A/B again”, reopen A/B, confirm placement and press START A/B.
