# AAXローカル試験の担当別確認

作業資料・未実行。この候補から組んだ実物の照合、実機、受入担当の判断は別です。

## 1. 両OS・対象を固定

3ccec845 の同じ source と外部SDK。診断、通常ホストのローカル試験、配布で成果を分ける。  
SDK/署名の利用資格は既存の正規担当。認証情報を票に入れない。  
固定commit、architecture、PRE/POSTそれぞれの由来を控える。過去の署名は代入しない。

出典: docs/aax_build_signing_entry.md:15-31

## 2. Mac・未署名

Universal診断ビルドの両スライス、両プラグインをまず揃える。  
外部SDK・フォントを使うならライセンス同意。未署名を普通のPro Tools用にしない。  
PRE/POSTとarm64/x86_64スライスの一致。診断receiptを照合。

出典: docs/aax_macos_universal_build_20260910.md:43-67

## 3. Mac・通常Pro Toolsでのローカル検証用

diagnostic-sign: PACE + Developer ID。公開用の公証・インストーラー処理はしない。  
所持者が既存の正規PACE認証・Apple署名を手配。未許可なら署名段だけ保留。  
診断receiptのsigned/pace_verified/apple_signedと両bundleの照合。ローカル試験可否と配布可否は別。

出典: docs/aax_macos_universal_build_20260910.md:69-96

## 4. Mac・配布への分岐

診断でなく正式の同一候補を公式手順で署名・公証し、提出したアーカイブと記録を対応させる。  
配布承認と正式担当が別途必要。今回は行わない。  
Accepted、公証ログ、提出物と入力の一致。署名成功を公証通過としない。

出典: docs/aax_macos_universal_build_20260910.md:113-132

## 5. Windows・x64未署名

x64のPRE/POSTと外部AAX SDK。診断向けと配布intentは区別。  
未署名診断には署名用資格は不要。ただし通常ホストにインストールしない。  
x64 PE、PRE/POST両方のbuild provenance。意図が異なる場合はそこで分ける。

出典: docs/aax_windows_build_20260910.md:26-54

## 6. Windows・正規の二重署名

通常ホスト用は承認されたfactoryの正規経路でPACEとAuthenticodeを一回の操作で適用。Macのdiagnostic-signと混同しない。  
既存署名権限・正規証明書・物理認証は所持者／担当の管理下で扱う。  
出力先を分け、PACE・Authenticode・発行者・タイムスタンプ・x64・sourceを両プラグインで照合。

出典: docs/aax_windows_build_20260910.md:72-95

## 7. 両OS・渡す段階

出力側と実際に読み込む側を別に照合する。署名済みとDAWでの動作合格は違う。  
ライセンスのある通常ホストを担当が利用。インストーラー・公開は別途。  
テスト用の同じセッションでPRE/POSTとbuildを照合し、実行証拠は実機票へ。この文書では未検証。

出典: docs/aax_build_signing_entry.md:135-146
