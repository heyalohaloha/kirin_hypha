# Mac U07Q v33z40：検証担当への準備差分（未実施）

固定候補は `958329dbdadd3a50cde1c83855c49d86c7c77f31`。以下は4段の**受け取り確認案**で、既存スクリプトの入口・権限には手を加えない。
`u07q-mac-plan.sh` は Plan/Build のみ。Plan は引数を表示するだけで候補照合を行わず、Build は古い 55ff80… 固定のため v33z40 に対しては未対応。
固定元を編集した状態や別版の出力で代用しない。正式担当が今後更新する場合も、準備するランチャーと実際にビルドする固定checkoutは分離する。

| 段 | 同じ候補のために見るもの | 済みにしないもの |
|---|---|---|
| Plan | 40桁の候補、対象のホスト×形式×**DAWプロセス**の1アーキ、専用のsource/build/trialを区別 | 版の照合・ビルド・認定 |
| Build | 既割当の検証Mac、固定・cleanのsourceおよび正規JUCE適用記録、新しいビルド根、同根のu07q archive、clock/taps/bridgeの三件、別製品と別根 | 画面起動、DAWロード、録音、認定 |
| Stage | 比較対象はPRE/POSTの各bundle tree受領とbridge SHA。両pluginの絶対参照先は同じbuild内bridge一箇所。現行にはこの段のコマンドもコピー受領もない | DAWスキャン・実ロード・差替・AAX署名 |
| Collect | 同じUUIDの結果に結び付く host/version/OS/arch/PID/wrapper/plan/run、実設定bufferと実callback長を別々に、下記5点の原本・控えSHA | 状態判断・安全審査・実機認定 |

AUは `Kirin Hypha PRE/POST.component`、VST3は `Kirin Hypha PRE/POST.vst3`、AAXは `Kirin Hypha PRE/POST.aaxplugin`。
表示名は `PRE Kirin Hypha` / `POST Kirin Hypha`。ビルドしただけでは既定プラグイン先にコピーされない。
主Mac・製品の保存先・既存bundle・署名済み実体は変えない。絶対リンクのbridgeは移さず、合成Universalや再署名を行わない。
両アーキが必要でも、このU07Qでは `arm64` と `x86_64` を別の固定私的ビルド・別のDAW実行・別の受け取りにする。製品のUniversalとは別。
Pro Tools AAXは既存の外部SDK利用承認、通常ホストで必要なDeveloper/PACE、私用のみ・配布用フラグOFFの条件に従う。
過去の別バイナリの署名や未署名ビルドでは代用せず、ここでは既発行記録の一致だけを扱う。

対応する試行行は REAPER AU/VST3、Cubase VST3、Studio Pro AU/VST3、Pro Tools AAX。それぞれ初回の実ロード、時計、終了結果、復元の根拠が必要。
AU/VST3/AAXはそれぞれ AU render / VST3 continuous / AAX DAE。特にStudio ProではHALの観察だけをVST3/AUの時計の成立としない。
過去B71 Logic AUの判定と、通常製品のAPP/MEASURE/VU等の検証結果は、これらの試験行には転記しない。

固定ソースは `Controller.cpp:15–18,81,94,173–182` でユーザDocuments配下の `Kirin Hypha U07Q/<UUID>` を使う。
過去別版でのApplication Support実測は別。現地では実際の `observed.json` / `pin.json` / 結果を同一起動で識別し、推定の場所を採用しない。
`evidence.json`、`A.f32`、`B.f32`、`M.f32`、`callbacks.csv` の5点を、準備した固定先で試行ごとに別に保全。
`evidence.json` 自身のSHAは独立した保全記録、残り4点はその記載と原本および控えを照合する。欠落・中断・相違は原本を保全し、不合格確定や合格に読み替えない。

`mac_candidate_receipt.mjs` は受取済み試行台帳に記載された値を比較する関数案のみ。候補・形式・受け取りの取り違えを区別する。
記載されたSHAは独立採取が必要で、この関数は実ファイルを読まず、署名やパス安全性、実ロード、隔離、時計、実音、合否を判定しない。
`preTree/postTree` は既存の全bundle manifest（相対パス/サイズ/SHA）に対するSHA。単一実行体のSHAとは別。
実機では読み込まれたPRE、POST、bridge各実体のパス・ファイルSHAを同じPIDから別に保全する。試行JSONの `executable` は名前でありパスではない。
