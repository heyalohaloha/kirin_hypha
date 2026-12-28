# 音で数字を確かめる

空の試験プロジェクトだけで行います。音声出力を低くして、48 kHz、24 bit、stereoファイルを使用します。音源は作成済みの曲と混ぜず、新しい試験用フォルダに `node scripts/make_check_signals.mjs NEW_DIRECTORY` で8本を生成します。同一環境で同じ入力ならmanifestのSHA-256も一致します。

1. DAWのstereo trackに1本ずつ置き、fader 0 dB、pan/balance center、mono切替なし、SRCなし、master normalisation/limiterなしにします。
2. 同じstereo track内でHypha PRE →（処理なし）→ POSTの順に挿します。比較は受信/対応時刻が確定してから。音量合わせ・別の試聴音源・APPは終了し、元のDAW音声に戻します。
3. 各試験前にReset Meter Session。8秒/12秒を最初から1回再生し、停止前に末尾のM/Sを読みます。短尺300msは端を越えて無音やloopを足さず、処理した標本だけを記録する時、Iは未測定、MとSはまだ足りない窓を無音として数えた値（表の値）になります。DAWが追加の無音を送る時は同じ窓として比較しません。
4. LEVELでI/M/S/TP（CRESTはTRACKを選んだ時）、SPACEでCORR、倍音は停止中SIGNAL/AUTOの対応結果を確認します。L/R単独と逆相を合算しません。未測定は0とは別です。

下表は試験信号の**独立計算**です。末尾M/Sはそれぞれ400ms/3秒、Iは400ms/75% overlapと絶対−70 LUFS・相対−10 LU gate、TPは独立32倍補間による近似。CREST欄は全fileであり、Hyphaの400ms表示と同じではない場合があります。1kHz定常のCRESTのみ3.01dBを直接比較し、2段/端ramp/pinkの値は全体参考です。試験の目安はI/M/S ±0.1 LU、一致性TP±0.2 dB（12kHzはアナログ真峰−6.0 dBTPとサンプル−9.01 dBFSの区別）、CREST±0.1 dB、CORR±0.01、H2±0.1 dB。これらは個別検算の許容線であり、[EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf) の全適合を証明しません。

| File | I (LUFS) | M end (LUFS) | S end (LUFS) | sample (dBFS) | TP (dBTP) | whole-file crest (dB) | correlation | H2 (dBc) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 01_sine_minus18.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | 1.00 | — |
| 02_pink_minus20_LUFS.wav | -20.00 | -20.07 | -20.00 | -10.65 | -10.65 | 13.09 | 1.00 | — |
| 03_two_levels_gate.wav | -18.16 | -59.99 | -59.99 | -18.00 | -18.00 | 6.02 | 1.00 | — |
| 04_between_samples.wav | -2.67 | -3.44 | -2.75 | -9.01 | -6.00 | 0.07 | 1.00 | — |
| 05_left_only.wav | -21.00 | -21.00 | -21.00 | -18.00 | -18.00 | 6.02 | — | — |
| 06_opposite_polarity.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | -1.00 | — |
| 07_short_300ms.wav | — | -19.24 | -27.99 | -18.00 | -18.00 | 3.01 | 1.00 | — |
| 08_second_harmonic_minus40.wav | -17.99 | -17.99 | -17.99 | -18.00 | -18.00 | 3.01 | 1.00 | -40.00 |


## 停止中の測定（期待値の例、実DAWの操作結果ではない）
DAW付属のGain/EQをPREとPOSTの間に置き、stopped measureが対応する両側で受信できた時のみ判定します。
|処理|1kHz GAINの期待値|
|---|---:|
|Gain 0 dB|0.00 dB|
|Gain −6 dB|−6.00 dB|
|ベルEQ 1kHz、中心+3 dB、定常LTI|+3.00 dB|
許容差は±0.1dBの検算目安、EQの実設定/中心/遅延/自動補償/信号不足は別確認。実機の結果は未確認です。

## 合わない時に見る4つ
パン法則（中央での扱い）、トラックとクリップのgain（0dB）、mono/stereo・interleave（左右を合算しない）、サンプルレート変換（48 kHzのまま）。次にPRE/POST同一時刻と配線、停止中の処理可否を確認。設定値はDAWの版・projectごとに異なるため実際の値を見ます。

|DAW|公式説明|確認箇所（導入版の実設定は未確認）|
|---|---|---|
| Logic Pro | [Audio project settings](https://support.apple.com/en-is/guide/logicpro/lgcp4f230784/mac), [pan/balance](https://support.apple.com/en-au/guide/logicpro/lgcpeea2e44c/10.7/mac/11.0) | プロジェクトの Pan Law。mono pan と stereo balance は別。 |
| REAPER | [User guide](https://dlx.reaper.fm/userguide/html/) | Project Settings/トラック個別設定、stereo balance/mono pan、master mono mode。 |
| Cubase | [Project Setup](https://www.steinberg.help/r/cubase-le/15.0/en/cubase_nuendo/topics/project_handling/project_handling_project_setup_dialog_r.html?contentId=z_oTJbGZMAIPgV7PfbA4sw), [Stereo Combined Panner](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/mixconsole/mixconsole_stereo_combined_panner_c.html?contentId=7d890BkiHhy5p3ttor3a9A) | Stereo Pan Law と左右連動panner。mono合算は元stereoと同じではない。 |
| Pro Tools | [Stereo Pan Depth](https://apps.avid.com/ProToolsHelp/version2024.10/enu/Content/Pro%20Tools%20Reference%20Guide/Part9_Mixing/Stereo_Pan_Depth.htm), [Audio I/O Paths](https://apps.avid.com/ProToolsHelp/versioncurrent/enu/Content/Pro%20Tools%20Reference%20Guide/Part9_Mixing/Audio_Input_and_Output_Paths.htm) | SessionのPan Depth、stereoトラックとbus幅。 |
| Studio One | [PreSonus mono/stereo track guide](https://support.presonus.com/hc/en-us/articles/210045973-Why-do-I-only-hear-the-signal-I-m-recording-in-the-left-or-right-speaker) | mono/stereoトラックは公式説明あり、導入版Pan Lawは未確認。 |
| Sonar | [Configuring panning laws](https://legacy.cakewalk.com/Documentation?help=Playback.27.html&language=3&product=SONAR), [Mono/stereo status](https://legacy.cakewalk.com/Documentation?help=Playback.19.html&language=3&product=SONAR) | Stereo Panning Law設定、track interleaveでplug-in入口が変わる。 |
