# U07Q 現地担当用：Windows（候補は -Expected に渡す 40 桁の commit）

検証専用。正式製品の合格ではありません。ビルド・起動・音・実機は未実施です。Windowsは監督が既存の経路、Macは窓1と監督が指定検証機を使用。主Macでのビルド、他機への転用、署名・公開・通常製品の上書きなし。

## ビルドと同一性
既存の固定checkout・対応済みJUCEだけを使用。KIRIN_HYPHA_U07Q=ON。CMakeの専用Rust archiveは同じ候補からu07q機能を付けて作ります。KIRIN_FFI_LIB外部指定禁止。MSVC v143/x64、Release。まずPlan。Build→Stageは明示した専用フォルダだけ。PRE/POSTのKirinU07QBridge.dllを両方照合する。標準プラグインフォルダの置換は自動では行わず、現地監督が既存の導入・復帰手順を使用。Collectは指定試行のコピーとハッシュだけ。
kirin_u07q_clock / taps / bridge は導入チェックで、DAWの合格ではない。開始画面・入出力・実設定bufferとcallback長・素材・PRE/POST/bridgeの実ロード先とSHA・試行UUIDを一度だけ残す。

## 17機能とU07Qの20行は別
同封の表は17機能。U07QのA0–A11 / B0–B3 / M0–M3の20行は既存正本で別扱い。現地の30分で可能な行から進める。APPとVUは同候補の通常版で確認し、U07Q合格と混ぜない。DAWでの新規録音と旧Recordファイルの扱いは別。B71はLogic AUのみで、他の形式・ホスト・OSに合格を移さない。

独立無出力経路→Source PRE→Passive A→対象→POST→Passive B。A/Bの正対照、無音、同じ停止位置と時計、同じ試行run、表示された段と上限、POST消音を別々に見る。不明なら発音させず他の独立準備へ進む。evidence.json・A.f32/B.f32/M.f32・callbacks.csvの実体とSHA・設定原本を保全。framesはcallback長、buffer_framesは設定値。画面着色・clone・接続だけで音の証拠にしない。保護を回避しない。
