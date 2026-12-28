# Windows U07Q：v33z99から受領まで（現地担当用の控え）

この表は非公開の手順です。固定基点は Hypha v33z99 `7f697be8f2c365226437e3ad750a2a3ac105afae`。**この版での Windows ビルド結果、実ロード、7試行の記録、主管確定判定票は、この確認では受領していません。** 旧版のファイル、履歴上の成功、Mac での読取合格を充当しません。機器、起動、音、実行、認定を開始する依頼ではありません。

## 1. 一組ごとに準備済みか確認する

| DAW | 形式 | 現地で既存の通常入口 | 設定・実ロードを見分ける点 | 私的保管と受領 |
|---|---|---|---|---|
| REAPER | VST3 | 専用Audio Track → FX Chain → VST3 → PRE/POST | Audio Device、停止時FX処理、anticipative、対象がmaster/root/childのどれか | Stage/Collectの `REAPER` |
| Cubase | VST3 | 専用Audio Track → Audio Inserts → VST3 → PRE/POST | Audio System、ASIO-Guard、トラック監視、停止と実処理 | Stage/Collectの `Cubase` |
| Sonar/Cakewalk | VST3 | 専用Audio Track → FX Rack → PRE/POST | Audio/Driver Settings、正確なホスト名・版、エンジンとtransportを分ける | Stage/Collectの `Sonar`。審査表の表示名は `Sonar/Cakewalk` |
| Studio Pro | VST3 | 専用Audio Track → Effects/Inserts → PRE/POST | Audio Setup、Device Block、Dropout Protection、停止時処理を分ける | Stage/Collectの `StudioPro`。審査表の表示名は `Studio Pro` |
| Pro Tools | AAX | 専用stereo Audio Track → Inserts → PRE/POST | Playback Engine、当該 Windows での正規 Native AAX、実ロードしたPRE/POST/Bridge | **VST3のPlan/Stage/Collectでは扱わない。** 正規AAXの私的原本と実ロード資料を別受領。Windows審査表の `Pro Tools` / `AAX` へ |

依頼元から受け取るものは、対象候補の完全SHA、該当Windows/版、ホスト/版/形式、検証専用プロジェクト、既存権限、該当ハッシュの実体、使える時間。最初の比較で**ディスク上のファイルに加えて実ロード**を読む。アプリ名、フォルダ名、同じ版表示だけでは一致にならない。ホスト固有の起動パスが未提示なら、既定経路の現地担当へ不足を返し、別ホストのパスを推測しない。

VST3用ヘルパーの既存受渡し（新規構築の監査ではない）：

- **Plan**：`-ExpectedCommit` と `-Source`、明示した相異なる `-BuildDir` / `-TrialDir`、対象 `-HostName` を読む。設定文字列の表示まで。原本との一致やホスト起動を証明しない。
- **Build**：既存Build担当の同一候補・専用root・x64/Release隔離3試験の受領を使う。既存rootを再利用して再ビルドしない。CTest受領と実DAW合格を分け、案内でCMake設定を書き換えない。
- **Stage**：同一Build受領、単発 `-TrialId`、同一private build内の `-PreBundle` と `-PostBundle`。私的 `<TrialDir>\<token>\<TrialId>\bundles` とコピーのハッシュ。既存ホストの導入・復帰は現地の正規手順で別。Stageのコピーは標準プラグイン置き場には書かず、ホストは起動しない。
- **Collect**：別個の `-EvidenceDir` に当該試行の原本5点が揃ってから。同じ候補、原本フォルダUUID、PRE/POST/A/Bの実行主体、原本とコピーのハッシュを確かめる。私的 `<TrialDir>\<token>\<TrialId>\evidence` と `SHA256-receipt.json`。一つの試行のコピーであって7試行の実機判定ではない。

## 2. 通常画面での7試行を混ぜない

既存の[実機手順](../../hypha_u07q.md#実機での操作)の隔離、正の対照、停止中の処理、時刻、同じ試行、出力条件が先。信号を発する条件、許可、他作業の状態に変更を加えない。安全対照を満たさなければ音を出さず、その一組だけを未確認とする。現地担当が既存許可の範囲で、Source PRE → Passive A → 測定対象 → POST → Passive B の役・接続を確認し、設定bufferと実callback長を別に控える。旧ログの528/480 framesなどは設定bufferの代用にならない。

| 試行 | 種別 | 既存の表示で見るもの |
|---|---|---|
| 1 | 安全確認1 | 初回の表示・対照・同じ押下・完了/解除後・原本 |
| 2 | 安全確認2 | 1の保存後、新しい押下、前と混ぜない原本 |
| 3 | 安全確認3 | 2の保存後、同じ経路の新しい押下と原本 |
| 4 | 既存計画の上限の安全確認 | 3の保存後。表示の段と計画を読む。途中で計画や上限を変えない |
| 5 | 独立反復1 | 4の保存後、同じ系列・新しい押下・別UUID |
| 6 | 独立反復2 | 5の保存後、同じ系列・新しい押下・別UUID |
| 7 | 独立反復3 | 6の保存後、収録終了の表示と7個目の原本。審査は別 |

各行は、通常画面の準備→同一押下→PRE 書込みと POST 収録→独立した静音の確認→解除→保存読戻し。始まらない、証拠が部分のみ、解除が出ない、同一性が怪しい、ほかの経路や環境が変わった場合は、現在の原本と表示を保持して結果と混ぜず主管へ。7回を自動連打・無人操作しない。独立に準備できる別のDAWは引き続き確認対象にできる。

## 3. 保管名と審査の原本名は別

`TrialId` は保管用のラベルです。作成元の `Kirin Hypha U07Q/<原本UUID>/` のUUIDは `evidence.json` の試行IDに一致し、1試行につき `evidence.json` / `A.f32` / `B.f32` / `M.f32` / `callbacks.csv` の5点です。主管の正規判定票が参照するのは、**判定票と同じ親にある、元のUUID名を保った7つのフォルダ**。手元の `<TrialId>/evidence` や `SHA256-receipt.json` をそのまま判定票扱いにすると審査は通りません。

- 主管の原本保管・引継ぎ時に「段、原本UUID、私的保存先、証拠5点の照合、実機記録の参照」の対応を一度控える。コピーする作業が既存権限に含まれる場合のみ、主管の指定済み私的受領先へ元UUID名を保ち、バイトとSHAを再照合する。原本、JSON中のUUID、主管票、実機成否を書き換えない。
- 主管が実機判定を確定するまで、正規判定票を作らない。受領時に候補完全SHA、判定票の指定相対パスと独立確認したSHA-256、Windowsホスト名と形式、同一の7段を照合する。候補SHAと**読み取り用checkout**のSHAは別引数であり、片方をもう一方の代わりにしない。
- [既存のWindows読み取り手順](u07q-win-receipt-order.ja.md)：`u07q-win-review.ps1` / `windows_receipt_review.mjs` は、出力が全件審査案のとき終了0。欠落や個別不一致は2、manifest全体の候補不一致など入力不正は1。**0でも `qualification:false`**。出力した草稿を認定表へ自動反映しない。AAXも閲覧表では受け付けるが、それはVST3による導入・収録の許可ではない。
