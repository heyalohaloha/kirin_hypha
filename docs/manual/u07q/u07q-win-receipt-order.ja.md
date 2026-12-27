# Windows U07Q: 5 DAW の受入用資料
順は REAPER → Cubase → Sonar/Cakewalk → Studio Pro → Pro Tools。ある DAW の素材がない場合、別の準備済み DAW を先に進める。
[候補を固定する当日の確認表と、保管名から審査用UUIDへの引継ぎ](u07q-win-v33z99-run-sheet.ja.md)を先に照合する。試験の合否と製品の認定は別。U07Qビルドが成功しただけでは、どのDAWも検証合格にならない。
| DAW | 形式 | 読み込む検証専用の組 | 開く入口と控え |
|---|---|---|---|
| REAPER | VST3 | 私的 Stage の PRE/POST と各 DLL | FX → VST3 → PRE/POST。Project、Audio Device、実ロード先を記録 |
| Cubase | VST3 | 私的 Stage の PRE/POST と各 DLL | Audio Inserts → VST3 → PRE/POST。Audio System、ASIO-Guard、監視状態を分ける |
| Sonar/Cakewalk | VST3 | 私的 Stage の PRE/POST と各 DLL | FX Rack → PRE/POST。Audio / Driver Settings、正確なホスト名を記録 |
| Studio Pro | VST3 | 私的 Stage の PRE/POST と各 DLL | Effects → PRE/POST。Audio Setup とホストの正式表示名を記録 |
| Pro Tools | AAX | 独立した許可済みのAAX版で、通常のSDK、PACE・ライセンス手順を保持 | Inserts → PRE/POST。Playback Engine と実ロードされたAAXを記録。私的VST3 Stageで代用しない |
VST3の通常インストール先やAAXのプラグイン置き場への書き込みは、この引継ぎ・スクリプトの対象外。既定の検証用導入・復帰を現地担当が行う。
各試行は `evidence.json` と `A.f32`、`B.f32`、`M.f32`、`callbacks.csv` の5点。Stage/Collectは1試行の保管、承認は別。Collectの保管名 `<TrialId>\evidence` を判定票の隣にそのまま置いても審査では読めない。審査用の正規票には、変更していない原本UUIDをフォルダ名として、7試行を個別に対応させる。
判定票の参照は `accept/REAL_…/U07/<id>/SUPERVISOR-JUDGE.json`。監督が確定した同一コミットの判定票パス・実体SHAを名指ししたJSONだけを入力。
形は `{"schema":"kirin-u07q-windows-approval-input-v1","commit":"<40桁完全SHA>","receipts":[{"family":"REAPER","wrapper":"VST3","judgment":"accept/REAL_1219/U07/reaper/SUPERVISOR-JUDGE.json","judgmentSha":"<判定票のSHA-256>"}]}`。
`u07q-win-review.ps1 -ExpectedCommit ... -Source ... -ReviewerCommit ... -ApprovalRoot ... -Manifest ...` は欠落や別commit、別ホスト、別形式、無効な試行を分けて出力する。0は全件で「審査案を組み立てられた」、2は欠落・不一致あり、1は入力不正。認定表を書かないし、単独では正式認定しない。検証対象のコミットと読取スクリプトのクリーンなコミットは独立に指定するので、旧候補の受取も検証対象として区別できる。
