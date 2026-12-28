# Kirin Hypha changes

[Public releases and downloads](https://github.com/heyalohaloha/kirin_hypha/releases)

## 1.1.60

See the [English and Japanese release notes](docs/release/1.1.60-notes-draft.md).
Download the matching release from the official website or GitHub Releases. On Windows, check which formats the listed installer includes.
通常の入手先は、公式サイトと同じ版のGitHub Releaseです。Windowsはインストーラーの対応形式を確かめます。

### English

- **Numbers that change from 1.1.59:** PSR now uses the highest True Peak over three seconds, not the 400 ms sample peak. True Peak at 96–192 kHz uses 4x oversampling. Loudness follows BS.1770-6: above 48 kHz, content above 24 kHz is left out of M, S, I and LRA. Reference comparison values keep the earlier formula. Loudness at rates other than 48 kHz can move by up to 0.04 dB. LRA shows a dash until it qualifies.
- **Where stopped measurement starts:** On Mac: Logic Pro (AU, macOS 14.2 or later), Studio Pro (AU and VST3), REAPER (VST3), Live (VST3), Bitwig Studio (VST3) and Pro Tools (AAX, macOS 14.2 or later). On Windows: Cubase, Studio Pro, REAPER and Sonar (VST3) and Pro Tools (AAX). In other setups, use SOUND while playing.
- **Kirin OS:** Live LEVEL, VU and FREQ values are passed to a compatible Kirin OS.
- **Screens:** Measured lines are smooth curves. TIME difference lines stay after stopping. Reference’s entry offers app audio or a Kirin OS track. Saved images carry no extra text data.
- **LEVEL:** At 600×400 and above, drag the line above the graph to resize it. The line follows the pointer until you release it. MENU → **LEVEL layout** offers Larger numbers, Standard, Larger graph and Largest graph. With the line focused, use Up/Down to step through them. Larger graph, the default, puts the readings in one row above the graph; double-click the line to return to it. Reopening a saved project restores your choice. In windows smaller than 900×600, the number area stops growing while the graph can still be read. Numbers now change every 0.4 seconds by default; 1.1.59 updated them with every new reading (**LIVE** is still available).
- **TIME and SPACE:** TIME HISTORY’s True Peak line and number are the highest value of the last 3 seconds. SPACE now draws left-only sound toward the upper left and right-only toward the upper right, the reverse of 1.1.59. BAL names the louder side, the largest screen’s MONO SUM fills what the mono sum loses, and the 6-second history under it is gone. LEVEL’s graph and SPACE say “No input” when no sound arrives. When a POST − PRE difference stays past 12 dB, the LEVEL and TIME scale widens to ±24 or ±48. RUN shows the latest pass’s maximum LUFS-M large.
- **PRE list:** It shows the track name the DAW provides, not only in REAPER.
- **MEASURE:** SOUND compares a matched 400 ms interval in stereo PRE and POST. AUTO runs a series; SIGNAL runs the selected plan. With playback stopped, the screen distinguishes missing processing, device-buffer information and timing. See the [MEASURE host and format list](docs/manual/screen_and_keys.md#auto-and-signal).
- **Stopped MEASURE:** SIGNAL’s MENU follows the current confirmation or shows the next check. AUTO can put long guidance below the controls or in the plot area when the window is small; dBFS labels stay evenly spaced in value. AUTO’s short Sonar/Cakewalk buffer notice can say **Open Driver Settings**.
- **AUTO progress and results:** The standard QUICK plan has 34 items (about 7 min); FULL has 184 (about 30 min). The plan time is approximate; the current estimate can update while measuring. An interrupted run is distinct from a finished result with gaps. A saved partial result can be reviewed in Lens, but opening it does not resume measurement.
- **Compare AUTO results:** Choose **Keep this AUTO result as A** in MENU, measure again, then **Compare AUTO results**. Both curves and the difference share one figure, and the largest difference is stated in a sentence. If the difference by input level is not the same as by frequency, that is stated too. The kept result lasts while the window stays open.
- **View results:** **View results** shows the conditions, the values and why anything could not be measured, on one screen.
- **When something goes wrong:** The notice says what happened, what it affects, what to do next and a short code, listed in the [troubleshooting guide](docs/manual/trouble.md).
- **Saved results:** Save acknowledgement is separate from reopening. **Open in Kirin OS** requests the original .hyphameasure file. Verify the displayed result in Kirin OS; AUTO's CSV is for spreadsheets.
- **Signal plots and processing load:** Pin two compatible SIGNAL results as **A** and **B**, then open **A | B** to compare their curves, not their sound. That view is separate from file export. In AUTO, **PRE to POST time** is measured against the time of one audio block, not total computer CPU use.
- **APP:** Once an app is active, **Compare menu ▾** opens choices without starting a match. **Match levels**, when enabled, remeasures the current app without opening the picker. After the first match, Hypha adjusts the overall level gradually and preserves musical dynamics. When you match again, playback continues and the level row shows progress. Gaps in app audio stay silent until the app resumes, you select **DAW**, or you end the comparison.
- **Matching an app:** The first match uses 10 seconds of received audio from each side. Waiting for sound does not count, and a peak-limited match can still be quieter than the DAW.
- **TIME, FREQ and Watch:** Read completed history, signal-limited bands and live or stale Watch data separately. LISTEN, BLIND and Reference show why the current comparison is not ready. In 5- and 10-round BLIND, early **REVEAL** requires at least one answer and both sources heard in the current round. Japanese BLIND guidance keeps action phrases together when they fit. On a connected display, at least 30 fresh updates per second and no more than 100 ms from audio to needle are hardware test targets, not measured performance.
- **FREQ and SHARP comparisons:** FREQ and SHARP do not present an earlier difference as a new result if they cannot confirm that PRE and POST refer to the same passage. While a new PRE/POST pair briefly waits for its first FREQ comparison, the display can say “Preparing analysis”. In SHARP, if PRE timing is known but POST timing is still unconfirmed, the screen can show “Preparing analysis”. If timing still cannot be confirmed, the message changes to “Analysis data unavailable”.
- **Comparing during Cycle:** LISTEN, BLIND and the differences can start when playback starts inside a cycle. A pair inserted or changed during playback needs one stop and play; Cycle can stay on. A cycle under 0.25 s cannot be compared; use a longer range. Playback before or after the cycle range works as with Cycle off.
- **Reference information:** Find links to the referral-code pages in English and Japanese in Reference’s information menu. When a song’s sample rate is below 40 kHz, its bands differ from A, so A is not drawn and the legend says so.
- **Reference and macOS permission:** When macOS does not let the DAW read a song, Hypha returns to A and names the setting to change. Once allowed, the song plays when you press it, never by itself.
- **Easier to read:** FREQ names a held MARK beside PRE and POST. A large window shows larger APP names, and the DAW row says when it plays without sound.
- **Meters and analysis views:** Choose the Glass or Ivory needle-meter finish, or **−10 dBFS** as a 0 VU reference. Eight optional analysis views can run at once; a waiting view starts when a slot frees.
- **Project state and shortcuts:** An unrecognised saved PRE disconnect value does not change the current choice. Windows-key combinations are left to Windows.
- **Pairing and old projects:** If the PRE pair changes with its menu still open, reopen the list before selecting. In REAPER, confirm a named PRE on a different track before pairing. Reopening a project with no saved MEASURE view shows the default without starting measurement. Save live results separately.
- **Recording changes:** Keep, All Keep and the Record workflow they started have been permanently removed. Previously saved record files are not deleted. DAW recording and live metering are unchanged.
- **Channels:** Mono and stereo; SOUND measures two-channel stereo. This release does not include 5.1-channel measurement.
- **Earlier measurement audits:** See the release notes for the EBU v05 and ITU-R BS.2217-2 file-test scope. Neither verifies the current candidate in a DAW.

### 日本語

- **1.1.59から変わる数：** PSRは3秒のTrue Peakの最大を使います。前は0.4秒のサンプルピークでした。96〜192 kHzのTrue Peakは4倍の細かさで測ります。ラウドネスはBS.1770-6に対応しました。48 kHzより上は、24 kHzより上の音を除きます。対象はM・S・I・LRAです。Referenceの比較の値は前の式のままです。48 kHz以外は最大0.04 dB変わります。LRAは条件を満たすまで「—」です。
- **停止中の測定を開始できる組：** MacはLogic Pro（AU、macOS 14.2以降）・Studio Pro（AUとVST3）・REAPER（VST3）・Live（VST3）・Bitwig Studio（VST3）・Pro Tools（AAX、macOS 14.2以降）です。WindowsはCubase・Studio Pro・REAPER・Sonar（VST3）とPro Tools（AAX）です。その他の組では、再生しながらSOUNDで測ります。
- **Kirin OS：** 再生中のLEVEL・VU・FREQの値を、対応するKirin OSへ渡します。
- **画面：** 測った値の線は滑らかな曲線です。TIMEの差の線は停止後も残ります。Referenceの入口でアプリの音かKirin OSの曲を選べます。保存画像に余分な文字情報を付けません。
- **LEVEL：** 600×400以上では、グラフの上の線を上下に引いて大きさを調整できます。引いている間は線が指に沿って動きます。MENUの **LEVELのレイアウト** では「数値を拡大」「標準」「グラフを拡大」「グラフを最大化」を選べます。線にフォーカスして上下キーで順に切り替え、初期設定の「グラフを拡大」は数字をグラフの上に1段で並べます。線をダブルクリックすると、この形に戻ります。保存したプロジェクトを開き直すと、選んだ位置に戻ります。900×600より小さい窓では、図が読める高さを残して数字の欄の広がりを止めます。数字は初めは0.4秒ごとに変わります。1.1.59は新しい値のたびでした（**LIVE** も選べます）。
- **TIMEとSPACE：** TIMEのHISTORYのTrue Peakの線と数は、直近3秒の最大です。SPACEはLだけの音が左上、Rだけの音が右上です。1.1.59とは左右が逆です。BALは大きい側を示し、一番大きい画面のMONO SUMは、モノにして減る分を塗ります。下の6秒の履歴はなくなりました。音が来ていない時は、LEVELの図とSPACEに「入力信号なし」と出ます。POSTとPREの差が12 dBを超え続ける時は、LEVELとTIMEの目盛が±24か±48に広がります。RUNは最新の回のLUFS-Mの最大を大きく表示します。
- **PREの一覧：** REAPER以外でも、DAWが渡すトラック名が出ます。
- **MEASURE：** SOUNDはPREとPOSTの揃った0.4秒を比べます。AUTOは複数の項目、SIGNALは選んだ計画を測ります。停止中の理由は、処理やバッファ、時刻ごとに分けて表示します。[DAW・形式の一覧](docs/manual/screen_and_keys.md#auto-and-signal)。
- **停止中のMEASURE：** SIGNALのMENUは、今の確認ボタン名か次の確認を出します。AUTOの長い理由は、操作欄の下かグラフの場所に出ます。dBFSの目盛りは一定の刻みです。SonarのAUTOの案内に **デバイスの設定を開く** と出る事があります。
- **AUTOの進み方と結果：** QUICKは34項目（約7分）、FULLは184項目（約30分）です。時間は目安です。途中停止と欠測を含む完走結果は別です。保存した途中結果はLensで見られます。開いても測定は再開しません。
- **AUTOの結果を比べる：** MENUの **このAUTO結果をAに保持** を押し、もう1度測ってから **AUTO結果を比較** を開きます。2つの線と差が同じ図に重なり、一番大きい差を文で示します。入力の音量ごとの差が周波数の差と違う時は、その差も示します。保持した結果は、画面を開いている間だけ残ります。
- **結果をその場で見る：** **結果を見る** で、測った条件、測定値、測れなかった理由を同じ画面で読めます。
- **困った時:** 本当の異常の時は、起きた事・影響・次の操作・短いコードを同じ知らせに表示します。コードの一覧は[困った時](docs/manual/trouble.ja.md)にあります。
- **保存した結果：** 保存の確認と再表示は別です。**Kirin OS で開く** は元の .hyphameasure を開く依頼です。結果はKirin OSで確かめます。AUTOのCSVは表計算用です。
- **測定グラフと処理負荷：** SIGNALの結果を **A** と **B** に登録し、**A | B** で比べます。音は切り替わりません。ファイルの保存とは別です。AUTOの **PRE→POSTの時間** は、音声処理1ブロックの時間に対する値です。パソコン全体の使用率ではありません。
- **APP：** 比較が有効な時、**比較メニュー ▾** は選択肢を開くだけです。**音量合わせ** が有効なら、選択画面を開かずに測り直します。初回の後も曲の強弱を保ちながら全体の音量差を少しずつ調整します。合わせ直し中も再生を続け、音量の行に進み具合を示します。アプリの音が途切れた間は無音になります。すぐDAWの音に戻すには **DAW** を押すか、比較を終了します。
- **アプリの音量合わせ：** 最初は、両側の受け取った音が各10秒要ります。無音の時間は含みません。ピークの上限でDAWより小さい時は、差が残ります。
- **TIME・FREQ・Watch：** 確定した履歴、信号が足りない帯域、今の値と古い値を分けます。BLINDの5回・10回モードは、途中でも **REVEAL** できます。条件は、1回以上回答し、今の回の両方を聴くことです。LISTEN・BLIND・Referenceは、成立しない理由を示します。日本語のBLINDは、幅が足りる時に「表示します」などの語を分けません。連動画面の速さは実機で検証します。目標は新しい値が毎秒30回以上、針の反応が100 ms以下です。この版の実測値ではありません。
- **FREQ・SHARPの比較表示：** 同じ区間と確かめられない時は、前の差を出しません。つないだ直後は「解析準備中」と出る事があります。SHARPは、確かめられない状態が続くと「解析データがありません」と出ます。
- **サイクル中の比較：** サイクルの中で再生を始めても、LISTEN・BLIND・差分が使えます。再生中に挿した時や組を替えた時は、再生を1回停止して再生し直します（サイクルは入れたままです）。0.25秒未満のサイクルでは比較できないので、範囲を長くします。範囲の前や後ろを再生している時は、サイクルなしと同じに使えます。
- **Referenceの案内：** Referenceの案内メニューから、日本語と英語の紹介コードページを開けます。サンプルレートが40 kHzより低い曲は、帯域がAと異なります。Aの線を重ねず、凡例に理由を表示します。
- **ReferenceとmacOSの許可：** macOSがDAWに曲の読み込みを許可していない時は、Aに戻り、変更する設定を示します。許可した後は、押した時だけ曲を再生します。
- **画面の読みやすさ：** FREQは、残したMARKの名をPREとPOSTの横に表示します。大きな窓ではAPPの名を大きく表示し、DAWの行は音が無いまま再生中の時も伝えます。
- **計器と解析画面：** 針式メーターはガラス（Hypha）と象牙（Kirin OS）から選べます。0 VUの基準に **−10 dBFS** を足しました。解析画面は同時に8つ使えます。待っていた画面は空きができると始まります。
- **保存した状態とキー：** 読めないPREの切断記録だけでは、今の選択を変えません。Windowsキーの組み合わせはHyphaが受け取りません。
- **PREとの接続と以前のプロジェクト：** メニューを開いている間にPREの組が変わったら開き直します。REAPERで別トラックのPREは、候補を確かめて組みます。MEASUREの表示が無いプロジェクトは既定の画面です。測定は始まりません。結果は別に保存します。
- **録音まわりの変更：** Keep、All Keep、およびそこから始めるRecordを廃止しました。保存済みの記録ファイルは削除されません。DAWの録音とリアルタイム測定は変わりません。
- **チャンネル：** モノラルとステレオ。SOUNDはステレオ（2ch）を測定します。この版には5.1ch測定を含みません。
- **過去の測定監査：** EBU v05とITU-R BS.2217-2の範囲はリリースノートにあります。現在の候補をDAWで検証した結果とは別です。
