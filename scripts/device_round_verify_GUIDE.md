# H608 実機の記録と判定（WindowsとMac共通）
1. 正本は編集しない。既存 device_round_xlsx / --plan の出力から担当カード1枚を JSON に保存。
2. 主管指定の試験フォルダに当回の普通の保存結果、AUTO の対応 CSV、観測者による当回の記録を置く。観測記録は製品の保存形式ではない。運用担当が観測を記入するための QA 補助形式。製品の表示と独立実音は別々に確かめる。
3. card-index.json に card (例: MR-1), candidate (製品バージョン文字列), candidateCommit (固定40桁), rate, buffer, startedAt (ISO8601), runs を記す。各 run は mode S/A/G/APP, run (AUTOは保存原本context.runと一致する文字列), candidate, candidateCommit, os, host, wrapper, rate, buffer, time, raw / csv / observation (各 {path,sha256} 相対パス) を持つ。AUTOの場合に限り standard は quick/full（任意）。SOUND/SIGNAL timeは保存原本 measured_at_unix_ms と一致させる。
4. observation JSON は run, mode, candidateCommit, time, facts の組。各行に必要な facts は verifier の分岐・テスト例に記載。未確認の欄は省略し、推測で true としない。原本・観測の根拠は主管が独立照合する。APPの場合は独立識別音の観測を伴う（画面だけでは不可）。本ツールは実音を捕捉せず、観測記録の整合だけ判定する。
5. PowerShell で Get-FileHash -Algorithm SHA256 -LiteralPath <指定ファイル> を使いSHAを確認し、既存の主管承認済み受渡先にカード、index、観測記録、保存原本・CSVを移す。Macで Node.js 24 を使い、node scripts/device_round.mjs --verify-card <card.json> <folder> を実行する。--tsv を後ろにつけると表の候補行を標準出力に出す。Windows側Node.jsも同じ読み取り方式だが今回はWindows実行未確認、純PowerShellの判定器ではない。
6. 「材料が足りない」は next の操作へ。「満たさない」は mixed と missing を確認。当回の原本・観測の不足を埋め、同じカードを再判定。cardIdentityをindex.resumeCardIdentityに保存しておけばカードが変わった時は拒否。過去のローカル満了を根拠に行を落とさない。通常の主管正式採録は既存 --retry + 主管の記録による。どの行も releaseGrade は not_assessed、候補版・実機の正式合否は主管が判断。
