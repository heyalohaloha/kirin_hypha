# Host and feature index / DAW・機能別の入口

This index gives directions, not a compatibility certificate for this version.
共通の入口とDAW別手順の有無を示す一覧です。実機確認済み一覧ではありません。

## Common entry points / 共通の入口

- **When you hear nothing / 音が出ないとき:** [English](no_sound.md#no-sound-en) · [日本語](no_sound.md#no-sound-ja).
- **SOUND:** [POST → MEASURE → SOUND](screen_and_keys.md#measure-in-post) · [SOUNDの測定と保存](screen_and_keys.ja.md#measure-sound-ja). Play the same stereo passage through PRE then POST. / 同じステレオ音声をPRE、POSTの順で通して再生します。
- **AUTO / SIGNAL:** [Stopped measurement](measure_stopped.md) · [停止中の測定](measure_stopped.ja.md). Stop playback first. For SIGNAL, choose a plan. Start only when the current DAW and plug-in format offer Start. / 再生を停止します。SIGNALは計画を選び、現在の経路で開始が有効になってから押します。
- **APP:** [Compare an app](live_compare.md#compare-with-audio-from-another-app). Select from POST → 2MIX → REFERENCE → APP; verify that audio arrives, and end comparison to return to normal DAW output. / アプリ選択、受音、通常DAW出力への復帰は別です。
- **Record files:** [Existing files and recording](record.md). Record new audio in the DAW, not in Hypha. / 新しく録る場合はDAWの録音を使い、保存済みファイルとは別に扱います。
- **Reference:** [Reference](reference.md). Choose a source and verify the audible switch. / 音源を選び、聴いて切り替えを確認します。
- **BLIND:** [Blind](blind.md). Hear both numbered sources before showing their assignments. / 両方の音を聴いてから割当を表示します。

## Host × feature navigation evidence / DAW × 機能ごとの案内根拠

- Headings below are documented entry points, not successful tests. “No host-specific evidence” is not a statement that the feature is unavailable. For AUTO and SIGNAL, [Stopped measurement by host](screen_and_keys.md#stopped-measurement-by-host) shows where Start is offered.
- 下の表は操作の入口を示すもので、実機の合否ではありません。「DAW固有の根拠なし」は、その機能が使えないという意味ではありません。AUTO・SIGNALを開始できるかは[停止測定のDAW別状況](screen_and_keys.md#stopped-measurement-by-host)を確認します。

| Host | SOUND | AUTO | SIGNAL | APP | Record files | Reference | BLIND |
|---|---|---|---|---|---|---|---|
| Logic Pro | Common guide only / 共通手順のみ | [EN](measure_stopped.md#logic) · [日本語](measure_stopped.ja.md#logic) | [EN](measure_stopped.md#logic) · [日本語](measure_stopped.ja.md#logic) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| REAPER | Common guide only / 共通手順のみ | [EN](measure_stopped.md#reaper) · [日本語](measure_stopped.ja.md#reaper) | [EN](measure_stopped.md#reaper) · [日本語](measure_stopped.ja.md#reaper) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Cubase | Common guide only / 共通手順のみ | [EN](measure_stopped.md#cubase) · [日本語](measure_stopped.ja.md#cubase) | [EN](measure_stopped.md#cubase) · [日本語](measure_stopped.ja.md#cubase) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Studio Pro | Common guide only / 共通手順のみ | [EN](measure_stopped.md#studio-pro) · [日本語](measure_stopped.ja.md#studio-pro) | [EN](measure_stopped.md#studio-pro) · [日本語](measure_stopped.ja.md#studio-pro) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Sonar | Common guide only / 共通手順のみ | [EN](measure_stopped.md#sonar) · [日本語](measure_stopped.ja.md#sonar) | [EN](measure_stopped.md#sonar) · [日本語](measure_stopped.ja.md#sonar) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Pro Tools | Common guide only / 共通手順のみ | [EN](measure_stopped.md#pro-tools) · [日本語](measure_stopped.ja.md#pro-tools) | [EN](measure_stopped.md#pro-tools) · [日本語](measure_stopped.ja.md#pro-tools) | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Ableton Live | Common guide only / 共通手順のみ | No host-specific evidence / DAW固有の根拠なし | No host-specific evidence / DAW固有の根拠なし | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |
| Bitwig Studio | Common guide only / 共通手順のみ | No host-specific evidence / DAW固有の根拠なし | No host-specific evidence / DAW固有の根拠なし | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ | Common guide only / 共通手順のみ |

Stopped AUTO and SIGNAL can be started in Logic Pro (AU, macOS 14.2 or later), Studio Pro (AU and VST3), REAPER (VST3), Live (VST3) and Bitwig Studio (VST3) on Mac, and Cubase, Studio Pro, REAPER and Sonar (VST3) and Pro Tools (AAX) on Windows. Pro Tools (AAX) on Mac is still being checked. This is not proof of saving and opening a result in Kirin OS.
停止中のAUTO・SIGNALを始められる組は次のとおりです。MacはLogic Pro（AU、macOS 14.2以降）・Studio Pro（AUとVST3）・REAPER（VST3）・Live（VST3）・Bitwig Studio（VST3）です。WindowsはCubase・Studio Pro・REAPER・Sonar（VST3）とPro Tools（AAX）です。MacのPro Tools（AAX）は確認中です。保存できたことやKirin OSで開けたことを示すものではありません。

Each setup link explains a host’s controls, not a pass. Check the [per-host record table](screen_and_keys.md#stopped-measurement-by-host) before using stopped measurement. / 各リンクは設定の確認手順です。合否は[DAW・形式ごとの確認の一覧](screen_and_keys.md#stopped-measurement-by-host)で確認します。

### Device setting and stopped processing / 装置の設定と停止中の処理

[Where to find the device buffer](device_buffer_guide.md#device-buffer-en) · [DAWごとのオーディオのバッファの確認先](device_buffer_guide.md#device-buffer-ja)

A device buffer setting and the actual stopped processing block are separate. Use POST's **Device buffer for AUTO and SIGNAL** only if it appears, and confirm the value already shown in the DAW's audio settings. This selection does not start a measurement. If the menu is absent or Start remains unavailable, keep playback stopped. Do not guess a buffer or use a previous measurement as evidence of a new one.

オーディオのバッファ設定と、停止中に実際に届いた処理サイズは別です。POSTに「AUTO・SIGNALのオーディオのバッファ」が表示された場合だけ、DAWのオーディオ設定に表示されている値を確認します。選んでも測定は始まりません。メニューが表示されない場合や開始が有効にならない場合は、再生を停止したままにします。設定値は推定せず、以前の測定結果を今回の測定の根拠にしないようにします。
