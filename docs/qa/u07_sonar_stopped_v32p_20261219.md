# U07 Sonar / Cakewalk 停止 AUTO・SIGNAL：v32p

Windows の既報は Cakewalk Sonar Free、48 kHz、設定 480、v31j VST3。SOUND と保存は成立したが AUTO は開始せず、SIGNAL はタブ未押下。480 は実験記録であり、プラグインの停止コールバック長としては未確認。旧 Cakewalk と v32p 実機は未確認。

| 段 | 観測の境界と次の対照 |
|---|---|
| 停止入力 | Sonar の Audio Engine と Always Stream Audio Through FX は操作条件。前後の処理を同じ停止・無録音の組で取り、設定の ON/OFF をそのまま判定に使わない。停止中の処理がない場合は今回の差分で別の理由として記録。 |
| 現在の設定 | ASIOと他のドライバを別にし、実際の DAW 設定バッファを同じ準備で独立読取。コールバックのフレーム数、以前の 480、Windows Audio の既定値は代用しない。 |
| まず隔離 U07Q | 現在の Sonar または Cakewalk の完全なロード身元、PRE/POST と A/B、ドライバ設定・停止時計を既存の U07Q で取得する。証跡の取れない操作は開始しない、音を再生して停止条件を作らない。 |
| 製品へ | 設定元・PRE/POST・停止時計・正規の安全証跡を揃えて主管へ。U07Q 用に手入力した値を製品 UI や正規認定表へ自動採用しない。Logic AU を評価した既存行を流用しない。 |

SOUND の 400 ms は再生中の比較を示すだけで、停止中の AUTO/SIGNAL の入口を成立させない。製品側の現在の停止条件を知るため、既存の opt-in receipt で「停止処理なし」と「停止観測あり、設定未確認」の両方を一度ずつ残す。現在の AUTO と SIGNAL の開始・保存・復帰は未合格。

一次資料: [Cakewalk Sonar: ASIO buffer/Audio setup](https://help.cakewalk.com/hc/en-us/articles/360021858253-Troubleshooting-Latency-and-Audio-Dropouts-in-Cakewalk-Sonar) ／ 既存 `docs/hypha_u07q.md`。
