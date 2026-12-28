# Studio Pro / Studio One 停止 AUTO・SIGNAL (v32p)

Windows Studio Pro 8 / VST3 / 48 kHz / v31j の実機記録：PDC 4096 で SOUND が合流せず、バイパスで再生中の SOUND は成立。停止 AUTO は設定バッファ未確認で押せず、SIGNAL のタブは未着手。SOUND/PDC と停止 AUTO/SIGNAL を分ける。

| ホスト | 別々に読む事実 |
|---|---|
| Windows Studio Pro / Studio One VST3 | 現在の Device Buffer Size / Device Block Size。Dropout Protection の処理サイズ・コールバック長を設定の代用にしない。停止中のPRE/POSTは別採取。 |
| Mac Studio Pro / Studio One VST3 | processに紐付けたHAL出力候補だけの場合はHAL-only。DAW処理設定・同時刻の停止処理が必須。 |
| Mac Studio Pro / Studio One AU | 旧 Studio One の AU に、検証版 U07Q の既存入口だけを追加する。ホスト版、AU、前後、現地設定の完全一致保持。 |
| Plugin Nap | Nap の状態と停止コールバックの有無は別。設定を勝手に変更しない。 |

[PreSonus公式: Plug-in Nap](https://support.presonus.com/hc/en-us/articles/29252442184333-Studio-One-Pro-7-Managing-CPU-usage-and-overcoming-high-CPU-problems-on-your-system) ／ [公式: I/O と処理バッファ](https://support.presonus.com/hc/en-us/articles/22234009300877-How-to-Improve-Computer-Performance-for-Digital-Audio) ／ docs/hypha_u07q.md。

製品の U07 正式行、独立設定値、通常画面で実機開始・保存・復帰は未取得。
