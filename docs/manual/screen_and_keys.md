# Screen language and keys

The screen is in English or Japanese, chosen under MENU → Display → Language. Keys work while the
Hypha window has focus; press F for the list of keys that work now. Keys Hypha does not use go to
the DAW. On Windows, shortcuts that use the Windows key, such as Windows+V, are not handled by Hypha.

[Back to the README](../../README.md#the-full-manual)

## Screen language

Hypha's screen is in English or Japanese. **MENU → Display → Language** chooses **English** or
**日本語**; until a choice is made, Hypha follows the system's display language. The choice is saved
for every PRE and POST, and open editors switch at once. In Japanese, what explains or reports is
Japanese: status lines, notices, hover help, menus, guidance and dialog text. Measurement labels,
abbreviations, legends, units and values (LEVEL, LUFS, TP, POST / Δ, MARK) stay as written, so the
layout and the measurement vocabulary are the same in both languages. Action labels are translated,
except Blind's **REVEAL** and **END**, which read the same in both. Names you give stay as written. The language changes
only what is drawn; plug-in names shown by the host, Record, `plugin_data`, the data exchanged with
Kirin OS, and every measurement stay the same.

A control that cannot be used now is greyed. Clicking it, or pressing its key, shows why on the
notice line and what makes it usable, for example **Choose the PRE first**. A greyed menu item has
its reason on the line under it. In both TRACK and 2MIX, TIME cycles through **HISTORY / RUN / SHARP / LIVE**.

## Meter finish

**MENU → Display → Meter finish** offers **Glass (Hypha)** (the default) and **Ivory (Kirin OS)**,
even when the needle meter is not visible. The finish is shared by the open Hypha windows. It
does not change readings, audio, the DAW project, or saved measurement images. If Hypha cannot
save the preference, the change lasts only for this session.

## Quick comparison in POST

1. Put PRE before the processing and POST after it; select that PRE in POST.
2. Use 2MIX for the full mix or TRACK for one track. Read a difference only after the comparison is established.
3. MEASURE → SOUND listens to the music as it plays. For AUTO or SIGNAL use a separate, empty measurement track and stop DAW playback first.
4. LISTEN and MATCH change audition levels, not the measurement. Before an export, end the comparison or use RETURN; confirm that POST is back at its normal level.

For this 1.1.60 guide, start in **POST → TRACK → LEVEL** for one track, or **POST → 2MIX → LEVEL**
for the full mix. Absolute POST is what leaves the chain; Δ is POST minus the selected PRE on a
confirmed common passage. A dash is not zero. When that difference stays past 12 dB,
the LEVEL and TIME scale widens to ±24 or ±48. **MENU → LISTEN** compares the sound, not the meter.
**MATCH** is audition level, not a change to the measurement. **END** restores ordinary POST;
if **RETURN** is still shown, use it and confirm the original level before export. **F** shows
the keys available on the current screen. Use the size button (for example **100%**) to enlarge; language is in **MENU → Display → Language**.

1.1.60でまず一つのトラックを見るなら **POST → TRACK → LEVEL**、曲全体なら
 **POST → 2MIX → LEVEL**。POSTは処理後の値、Δは同じ区間で確認できたPOST−PREです。
「—」はゼロではありません。**MENU → LISTEN** は音の比較、**MATCH** は試聴の音量合わせで、測定値は変えません。
書き出す前に **END**。**RETURN** が残っていたら押して、POSTが元の音量に戻ったことを確認します。
**F** で今使えるキー、**100%** などのサイズボタンで拡大、**MENU → 表示 → 言語** で言語を選べます。再生音はSOUND、
停止したままの測定準備は [AUTO・SIGNALの手順](measure_stopped.ja.md) を開きます。

### APPの右下メニュー / APP menu at the lower right

**右下の▼** が付いた **比較メニュー**はメニューを開くだけです。いまのアプリのまま測り直すときは **音量合わせ**、
相手を替えるときは **別のアプリを選択** を選びます。**DAW** は音を切り替えるだけです。
比較を終えるときは **比較を終了（DAWに戻る）** を選び、DAWの音が戻ったことを確認します。

The lower-right **Compare menu** button opens the menu. Choose **Match levels** to measure the same
app again, or **Choose another app** to switch apps. The **DAW** button changes what you hear
without ending the comparison. To finish, choose **End comparison (return to DAW)** and
confirm that the DAW audio has returned.


### When a difference is missing / 差が表示されないとき

| Current display | What to check / 次に確認すること |
|---|---|
| No matching PRE | Select the intended PRE in PRE connection. / **PREとの接続** で目的のPREを選びます。 |
| Waiting for a shared passage | Play audio through both places; a fixed wait does not guarantee a match. / PREとPOSTの両方に音を送ります。一定時間待てば必ず比較できるわけではありません。 |
| Timing differs | Check routing and delay compensation. / 経路とDAWの遅延補正を確認します。 |
| PRE or POST off / stopped | Enable the intended PRE or POST and check normal playback. / 目的のPREまたはPOSTを有効にし、再生を確認します。 |
| Different or unknown layout | Use matching mono or stereo layouts. / 同じモノラルまたはステレオの構成にそろえます。 |
| Held value | The last confirmed difference is not a new reading. / 保持している差は新しい測定値ではありません。 |
| Reference audition | Return to A before reading a new difference. / Aに戻ってから新しい差を確認します。 |
| Unsupported view or metric | Choose a supported view or metric. / 比較可能な表示または指標を選びます。 |
| Reference B/C missing | Select the intended reference and wait for current valid input. / 比較する音源を確認して、現在の有効な入力を待ちます。 |
| APP input missing | Check that the selected app and DAW are actually playing. A last match is not current input. / 選んだアプリとDAWの再生を確認。前回値は現在の入力ではありません。 |
| LISTEN / MATCH interrupted | Return to normal and read the current comparison status before comparing again. / 元の音に戻し、現在の比較状態を確認して再開します。 |
| BLIND concealed | A hidden identity is intentionally not shown. Listen to both sources and press **REVEAL** before **END**. / 匿名比較中の音源の識別情報は表示しません。両方を聴き、**END** の前に **REVEAL** を押します。 |

### Reading FREQ and SHARP status / FREQ・SHARPの表示の読み方

**PREPARING ANALYSIS** may appear briefly as a new PRE/POST pair waits for its first comparison. If the first usable audio arrives during that check, FREQ stays in preparation rather than briefly showing **ANALYSIS DATA UNAVAILABLE**. When Hypha cannot confirm the same passage, **ANALYSIS DATA UNAVAILABLE** means there is no current difference to read. Changing the pair clears the previous difference. Switching from SHARP to FREQ and back, or from LR to MID and back, needs newly confirmed matching audio. A current POST-only trace is not a PRE/POST result, and FREQ clears an old POST-only trace when it can no longer confirm that it belongs to the current input. In FREQ, follow a displayed LOW or Cycle instruction when it applies. In SHARP, PRE can be ready while POST still needs to be confirmed.

**解析準備中** は、新しいPREとPOSTで最初の比較を待っているときに表示されることがあります。その間に最初の比較に使える音が届くと、FREQは一時的に **解析データがありません** へ切り替わらず、準備を続けます。**解析データがありません** と出たら、今の区間の差は読み取れません。PREとPOSTの組が変わると、前の組の差は消えます。SHARPからFREQへ、またはLRからMIDへ切り替えて戻った場合も、新しく同じ区間の音を確認できてから比較を再開します。今のPOSTだけのグラフは、PREとPOSTの差ではありません。今の入力と確認できなくなると、FREQは古いPOSTだけのグラフも消します。FREQでLOWやCycleの案内が出た場合は、そちらを確認します。SHARPでは、PREが確認できてもPOSTはまだ確認できていない場合があります。

1.1.59から更新した場合も、これらは今の比較の表示です。保存済みの測定結果や再生音を変える表示ではありません。 / If you are updating from 1.1.59, these messages describe the current comparison. They do not change saved measurements or playback audio.

## MEASURE in POST

Play the song and open **MEASURE** on a stereo POST. **SOUND** uses two channels and shows the current POST loudness.
To compare, put a stereo PRE on the track feeding the stereo POST and select that PRE at the top
right if needed. Once both readings cover the same 400 ms, the screen also shows PRE and the
difference in LU. After resuming playback, wait for a fresh POST reading before comparing. If you
need to change an existing connection, stop playback first.

Before saving, check the values and reasons in [View results](measure_stopped.md#view-results) for the mode you used.

In **SOUND**, wait for **Save result** to appear. If the window is narrow, look under
**MENU → Save result**. To check the measurement time first, stop playback and keep SOUND open
with the same PRE selected. Choose **Save result** and save to a new **.hyphameasure** file
(which contains JSON). If you see **Keep playing to save**, let the same passage play through PRE and POST until **Save result** appears.
The time appears beside the button only when there is room.
The file contains the momentary PRE and POST loudness readings (LUFS-M, not integrated LUFS) and their difference (LU) from that 400 ms
window, not the six-second graph or audio. If the result changes before you confirm the destination,
Hypha does not save the changed result under the old request. To save the current reading, choose
**Save result** again. If “Show in folder:” appears with the folder and file names at the top, press that row to open the saved file’s location. This row is hidden for a previous copy. Press “Close” on the right to dismiss the notice.
If you see “Could not verify the save. Check the chosen folder before saving again.”, check that folder first. **Open in Kirin OS** requests that Kirin OS open the original saved result;
it does not confirm the result was displayed. If the button is unavailable or the result does not
appear, go to **Lens → Hypha → Open MEASURE result** and choose the saved .hyphameasure file.
If Hypha says **The saved result is no longer here.**, use that same Lens entry to select a moved
file. If you cannot find it, save the result again. Choosing an audio file does not reopen a result.


### AUTO and SIGNAL

Stop DAW playback before starting a measurement. In POST, open **MEASURE** and select the PRE
that feeds it. For **AUTO**, choose **QUICK** or **FULL** beside **AUTO MEASURE**. If those
buttons do not fit, open **MENU → AUTO duration** (**AUTOの長さ** in Japanese) when it is offered.
The displayed plan time is an estimate for that plan, not the time remaining in the current run. See
[the stopped-measurement guide](measure_stopped.md#auto-plans-and-time-left) for what the two plans cover.
Then choose **AUTO MEASURE** when it is ready. When Hypha asks for confirmation,
the button label can change to **Start measurement** or, for example, **Check −60 dBFS**.
Watch the master meter during both quiet checks. If it moves or you hear a sound, press **Stop**. Otherwise press **Start measurement** if asked.
Hypha offers a stopped start for AUTO and SIGNAL in these setups:

- Logic Pro / AU, macOS 14.2 or later
- REAPER / VST3 on macOS and Windows
- Studio Pro / AU and VST3 on macOS, VST3 on Windows
- Cubase and Sonar / VST3 on Windows
- Pro Tools / AAX on Windows
- Live and Bitwig Studio / VST3 on macOS

Pro Tools (AAX) on macOS is still being checked. An offered start does not establish a result for this version in your project. See the [support table by DAW](../release/1.1.60-daw-feature-evidence.md).

上の組で、停止中のAUTO・SIGNALを始められます。MacのPro Tools（AAX）は確認中です。[DAWごとの対応表](../release/1.1.60-daw-feature-evidence.md)も同じ内容です。
This is the record of host / format pairs checked so far, not the list of hosts that can load Hypha. An updated entry requires a check with that host and format; detection alone does not start either mode.

<a id="stopped-measurement-by-host"></a>
#### Stopped measurement by host / 停止測定のDAW別状況

A setup guide does not guarantee that a stopped measurement can start. If Start is unavailable, use SOUND during playback. An offered start does not prove that a new result was saved or opened in Kirin OS.

設定手順があっても停止測定を開始できるとは限りません。開始できないときは、再生中にSOUNDで測ります。開始できる組であることは、今回の結果を保存できたことやKirin OSで開けたことを示しません。

| DAW and format / DAW・形式 | Stopped start / 停止中の開始 | Current stopped-measurement status and next action (not results on this version) / この版の停止測定と次の操作（実機合否とは別） |
| --- | --- | --- |
| Logic Pro / macOS AU (14.2 or later / 14.2以降) | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:LogicPro:Au:mac recorded -->
| REAPER / macOS VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:Reaper:Vst3:mac recorded -->
| REAPER (separate AU format) / macOS AU | Start unavailable / 開始できません | Stopped measurement cannot start with this DAW and format. For playback measurements, choose SOUND. / このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。 | <!-- stopped-u07:Reaper:Au:mac unqualified -->
| REAPER / Windows VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:Reaper:Vst3:win recorded -->
| Cubase / macOS VST3 | Start unavailable / 開始できません | Stopped measurement cannot start with this DAW and format. For playback measurements, choose SOUND. / このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。 | <!-- stopped-u07:Cubase:Vst3:mac unqualified -->
| Cubase / Windows VST3 | Start offered / 開始できます | In the support table / 対応表の組。AUTO・SIGNALとも対象。 | <!-- stopped-u07:Cubase:Vst3:win recorded -->
| Studio Pro / macOS VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:StudioPro:Vst3:mac recorded -->
| Studio Pro / Windows VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:StudioPro:Vst3:win recorded -->
| Studio Pro / macOS AU | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:StudioPro:Au:mac recorded -->
| Sonar / Windows VST3 | Start offered / 開始できます | In the support table / 対応表の組。AUTO・SIGNALとも対象。 | <!-- stopped-u07:Cakewalk:Vst3:win recorded -->
| Pro Tools / macOS AAX (14.2 or later / 14.2以降) | Start offered / 開始できます | Checking / 確認中 | <!-- stopped-u07:ProTools:Aax:mac recorded -->
| Pro Tools / Windows AAX | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:ProTools:Aax:win recorded -->
| Ableton Live / macOS VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:AbletonLive:Vst3:mac recorded -->
| Ableton Live / Windows VST3 | Start unavailable / 開始できません | Stopped measurement cannot start with this DAW and format. For playback measurements, choose SOUND. / このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。 | <!-- stopped-u07:AbletonLive:Vst3:win unqualified -->
| Bitwig Studio / macOS VST3 | Start offered / 開始できます | In the support table / 対応表の組 | <!-- stopped-u07:Bitwig:Vst3:mac recorded -->
| Bitwig Studio / Windows VST3 | Start unavailable / 開始できません | Stopped measurement cannot start with this DAW and format. For playback measurements, choose SOUND. / このDAWと形式では停止測定を開始できません。再生中に測る場合はSOUNDを選択します。 | <!-- stopped-u07:Bitwig:Vst3:win unqualified -->

If MEASURE says stopped audio processing
is not available, use the indicated empty **software instrument** track with PRE then POST, not
Stereo Out, and keep playback stopped. For other hosts, follow that host's current notice; track
selection alone does not verify the device buffer or stopped audio. If Hypha reports a lost
callback or a changed format, wait for any render to finish and follow the shown recovery step.
See [Start AUTO or SIGNAL with the DAW stopped](measure_stopped.md) for the checks matched to each notice.

You can read the results as they appear. **NOT MEASURED**, **BELOW FLOOR**, **OUT OF RANGE**,
or **UNSETTLED** means there is no confirmed value for that item. AUTO continues with the next
eligible item. A result on screen does not confirm that the test has released the output. Follow the
current prompt and confirm that normal DAW output has returned before recording or rendering.
The time to finish depends on what the signal does and whether AUTO adds measurements.
The AUTO row called **PRE to POST time** opens the detail titled **PRE to POST time** (the chain’s elapsed interval in milliseconds). P50 is the median; P99 is the 99th percentile. A percentage here refers to the block time available, not total computer CPU usage, and not the CPU load of a plug-in: it is the time from the end of PRE to the start of POST, waiting included. If the processing time cannot be confirmed, the result has no processing-time value; this does not mean zero processing time or identify a device fault.

When the save sheet is offered, **Save result** uses the displayed location; **Change location...** lets you choose another folder. **Cancel** closes the sheet without starting a save. Check the local save acknowledgement before opening the result.

When **Save result** is available for AUTO, it saves a **.hyphameasure** file (JSON)
and a CSV with the same base name. **JSON saved. CSV could not be saved.** means only the
JSON was written. When the notice includes the new-name action (**Saved .hyphameasure, not .csv. Press Save result to save both.**), follow that action rather than overwriting the saved JSON. If **Open in Kirin OS** is offered for that result, use it to open the
original result; otherwise use the Lens route above. The CSV does not reopen a result.
Missing values are blank in the CSV, not zero; the .hyphameasure file contains the measurement time, DAW, one pair name and the separate PRE and POST instance IDs, not their individual display names.

AUTOの保存先では「測定結果（.hyphameasure）と同名のCSV」を確認します。
Kirin OSで取り込むのは測定結果の方です。「Kirin OS で開く」は開く依頼を送る操作です。
CSVで欠測した値は空欄です。測定結果（.hyphameasure）には測定日時、DAW、組の名前一つと、PRE／POSTそれぞれのIDを記録します。PRE／POSTの表示名は個別には記録しません。
If neither file was saved, check free space and write access on the destination volume; changing only the name does not free any space. If JSON alone was saved, keep that original. To produce both files, choose a new base name in a writable location.
Saving a result and opening it in a compatible Kirin OS installation are separate checks.
A completed save, or an offered **Open in Kirin OS** button, does not confirm the result was opened.

For **SIGNAL**, use **PLAN** under **Test signal plan** to choose what to measure. This does not
start a measurement. **WAVE** and **Hz** offer only choices that work with the current
plan and sample rate. If there is nothing to choose, the field shows the current value without
opening a menu. A previously measured, locked plan keeps its original settings. When ready, use
**REMEASURE** or use **MENU → Start SIGNAL measurement**. The menu can show the current
step instead, for example **Check −60 dBFS** or **Start measurement**. If a run is
not ready, it shows what to check instead of offering a start. Watch the master meter while you
press. [Stopped-state checks](measure_stopped.md#plan).

If you use **Stop** during a test tone, POST may show **TAIL ACTIVE** while its output is still
muted. A stop request or an empty meter is not confirmation that output has returned. Wait for
quiet and follow the prompt. If Hypha asks you to keep playback stopped, do not restart it to
clear the message. Use **MENU → Release SIGNAL output now** when offered. Confirm that
the original DAW output has returned before recording or rendering.

### A | B: compare measured curves in SIGNAL

When a SIGNAL result has a curve or harmonics to compare, use **A** or **B** to keep it, and then
measure and keep the other result. Open **A | B** when both can be compared. At a narrow width,
look under **MENU** for **Pin the measured curve as A**, **Pin the measured curve as B** or
**Compare measured curves, not audio**, when offered. Different plans or missing curves are
reported separately. A | B is a view of measurements, not an audio switch or a way to run a test.
Return to the individual result to use **Save result** when offered.

## Keys

Click the Hypha window and its keys work there. Hover a control to see its key, or press **F**
(**MENU > Keyboard shortcuts**) for the list of what works now. A key Hypha does not use goes back to the DAW, and so
do Space, the numeric keypad and anything held with Cmd, Ctrl or Alt. Some DAWs, including Logic Pro,
take letter keys first. Click the Hypha window before pressing a key; if it still does not work, use
the on-screen buttons to do the same thing instead.

| Keys | Does |
|---|---|
| Shift+1 to Shift+5 | LEVEL, TIME, FREQ, SPACE, REFERENCE |
| 5 | MEASURE (POST) |
| Q, W, E | LISTEN, A/B (asks for PRE2 and the placement first), BLIND (Version Blind in REF) |
| 1, 2 | PRE and POST in LISTEN, A and B in A/B, SOURCE 1 and 2 in BLIND |
| 1, 2, 3, 4 | A, B, C and V in REF |
| G, Shift+G | MATCH, the MATCH / AUTO choice |
| T, Shift+T | END, RETURN |
| Shift+E | REVEAL |
| A / D, Shift+A / D | Song, Version in REF |
| X / C, Shift+X / C | TIME page or REF tab, Cue in REF |
| Shift+Q / W | Reference set or CHECK SET in REF |
| Z, Shift+Z | Absolute reading, Δ |
| V, Shift+F, Shift+V | Hybrid VU, TP / Clip CLEAR, RESET (asks first) |
| Tab, Return, Esc | Next control, press it, close the list |

With focus inside one of these controls, the keys act on that control, not on a
new measurement:

| Focus | Keys |
|---|---|
| APP picker | Up / Down to move; Return selects the highlighted app; Esc cancels. On Mac, Tab / Shift+Tab moves through the app rows and Cancel. |
| AUTO result inventory | Tab reaches the inventory; Up / Down moves through the shown results. Return opens a result's details when it has a reading and a matching plan. The current measurement name is read-only; neither it nor a result row starts a test. |
| V / VERSION picker | Return opens the list; choose a row with the keyboard and press Return. During reconnection, choosing the currently selected Version again is an explicit request to reconnect. Esc cancels without changing the choice. |

A host can still take a key first. The screen-reader's own navigation commands
and spoken role may differ on Mac and Windows.

While BLIND is on in POST, the letter and number keys work only for BLIND (1, 2, Shift+E, T) and
**F** for the list; other assigned shortcuts show "End Blind Compare first".

Approving a level change and selecting the pair have no key of their own: Tab reaches them.

## Display controls in MENU

- In POST with BLIND closed, choose “Quick guide: compare PRE and POST” to review the first four steps.
- Choose “Keyboard shortcuts” or press **F** for the key list. Press Esc to close it. Tab moves forward and Shift+Tab moves back.
- Toggle “Show hover help” to control the explanations under the pointer. Where available, Jungle Mode is in the same menu.
- Enable “Hybrid VU during DAW recording” to see the needles when recording. Choose “Show selected view for this take” to return just for that recording.
- On LEVEL, open “LEVEL layout” for Larger numbers, Standard, Larger graph and Largest graph, in that order. You can also [drag the divider](observation_domains.md).

## Save an image

On a POST page other than REFERENCE, choose “Save measurement image (PNG only)” in MENU. Use “Save result” separately to keep the measurement data.
“Include PRE name”, “Include POST name” and “Include project name” are available when the corresponding names are known. Check “Include OS Guide” if a Kirin OS Guide is showing.
Choose Landscape (1200 × 630), Square (1080 × 1080) or Portrait (1080 × 1350), then choose a destination. To attach to a connected Work, check the name after “Attach to Work - ” and select the size inside that submenu.

## Check the loaded version

Click the heading on PRE and POST separately to check the loaded versions. Open “Update information and downloads (English)” or “Release notes”. To copy a link, choose the destination under “Copy official URL”.
Where update checks are available, toggle “Automatic update checks (at most once per 24 hours)”. If “Check for updates now” is unavailable, wait for the current check to finish or for the next permitted time.

## Retrying an action

- For “Start LISTEN first” or “Start BLIND first”, open that comparison in POST. For “LISTEN not started. Press LISTEN again”, press LISTEN again.
- For “PRE not found. Choose another PRE”, open PRE connection and select the PRE on the intended path. For “No PRE data. Check PRE”, check that audio reaches PRE.
- In FREQ, select the mode again for “MODE not changed. Choose again”. For “Play, then MARK”, press MARK during playback. For “No PSB. Check PRE and play again”, verify the pair and restart playback.
- For “TP / Clip not cleared. Retry CLEAR”, press Shift+F again.
- For “Target action failed. Check B and retry”, check the target selection and count in B. For “C: Check the file in Kirin OS”, verify the selected song in Kirin OS.
