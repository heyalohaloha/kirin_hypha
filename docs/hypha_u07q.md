# Hypha 1.1.60 U07Q 実機認定の手順

対象の実機確認には macOS の Logic・REAPER・Cubase・Studio Pro・Pro Tools、Windows の REAPER・Cubase・Sonar・Studio Pro・Pro Tools を含める。形式ごとの結果は[候補版の一覧](../README.md#candidate-verification--候補版の実機確認)で区別する。各組で実際に使った設定だけを記録する。製品の認定表には承認済みの組だけを載せる。認定専用バイナリを配布、公開、製品の上書きに使わない。

## 監督が検証機で作るもの

同じ完全なコミットで、指定の JUCE と既存パッチ一式を用意する。製品用と認定用でビルド先を分け、認定用の KIRIN_FFI_LIB は上書きしない。以下は Intel Mac の例。Apple Silicon ネイティブは arm64 に変更する。Windows はアーキテクチャ指定を -A x64 に替え、MSVC の Release を使う。

```sh
bash scripts/apply_juce_patches.sh
cmake -S juce_shell -B build-u07q -DKIRIN_HYPHA_U07Q=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64
cmake --build build-u07q --config Release
ctest --test-dir build-u07q -C Release -R '^kirin_u07q_(clock|taps|bridge)$' --output-on-failure
```

- AAX を含めるときは [AAX の手順](aax_build_signing_entry.md)に従い、利用可能な SDK に限り `-DKIRIN_HYPHA_AAX_SDK_PATH=<SDK>`、`-DKIRIN_HYPHA_AAX_SDK_LICENSE_CONFIRMED=ON`、`-DKIRIN_HYPHA_REQUIRE_AAX=ON` を加える。配布用スタンプは OFF。通常版 Pro Tools の PACE 要件を維持する。
- Mac は `build-u07q/u07q-host/libKirinU07QBridge.dylib` をビルド時の絶対パスに保つ。Windows は各バイナリ横の `KirinU07QBridge.dll` を含める。PRE・POST と共有ライブラリの実ロード先と SHA-256 を記録する。両モジュールが同一プロセスで同じ共有ライブラリを使えない場合は開始できない。
- 製品検証は別のビルド先で `-DKIRIN_HYPHA_U07Q=OFF -DKIRIN_HYPHA_BUILD_UI_RENDER_TESTS=ON -DKIRIN_HYPHA_BUILD_REFERENCE_AUDITION_TESTS=ON`。CTest は `kirin_measure_surface_contract`、`kirin_output_ownership`、`kirin_double_precision`。認定用の印や共有ライブラリ依存が製品に混入した場合は停止する。

### Windows の隔離ビルド

Visual Studio の x64 環境で、指定済みの同じ JUCE ソースとパッチを用いる。
製品版と認定用は別ディレクトリ。Windows の PRE・POST と DLL は同じ候補のものだけを一組にする。

```powershell
rustup target add x86_64-pc-windows-msvc
cmake -S juce_shell -B build-win-u07q -G "Visual Studio 17 2022" -A x64 -DKIRIN_HYPHA_U07Q=ON
cmake --build build-win-u07q --config Release
ctest --test-dir build-win-u07q -C Release -R '^kirin_u07q_(clock|taps|bridge)$' --output-on-failure
```

Windows のローカル診断は明示の有効化ファイルがある時だけ。連続した同じ理由は再記録せず、別の理由または正常状態を経た再発は記録する。現在と直前のファイルを各128 KiBに収めるため、古い観測が必要なら隔離検証後に確定したファイルを一式で保存する。

## 実機での操作

1. 専用の空プロジェクトを使う。物理モニターを閉じ、録音、入力モニター、外部出力、マスター送り、他の送りと分岐がないことを実際に確認する。実機票の隔離条件を満たせない場合は発音させない。前後の信号、分岐、測定下限を別に確認できる状態を保つ。
2. 一度に一経路を直列に置く。**PRE → PRE（A）→ 測定対象 → POST → PRE（B）**。各 PRE の MENU で順に `Use as source PRE`、`Passive A after PRE`、`Passive B after POST` を選ぶ。POST の相手は先頭の PRE に固定する。A は直後、B は最下流、M は消音する前の POST 入力。
3. 役を選んだ後、隔離した経路で既知の正の対照を A・B の両方で確認し、観測の記録を実機票へ残す。内部では各点で振幅 1e-5 超の入力が過去10分以内にあったことを要求する。停止して入力を無音にし、停止中も処理されることを確かめる。再生、録音、他の比較、Record、バイパス、オフライン処理中は開始しない。
4. POST で MEASURE → SIGNAL を開き、MENU → `Save passive settings / reset series`。OS の書類フォルダにある `Kirin Hypha U07Q/observed.json` を同じ場所に `pin.json` として複製する。DAW 設定画面の証拠を保存し、`buffer_frames` の 0 をその設定の整数に替える。`frames` は実コールバック長なので代用しない。復元や再準備後は新たに確認する。確認用の `confirmation` は変更しない。
5. 同期と EQ は既定の sweep、コンプ用に 1 kHz を使うときだけ `tone` を true にする。既定の上限は −20 dBFS。実機票でしきい値 −18 dBFS を越える試験をするときだけ tone で `peak_dbfs` を −14 に明示変更する。対象や計画を変えるごとに手順3から新しい系列を始める。
6. POST の MENU → `Prepare next SIGNAL take`。0.5秒以上の無音と両側の時計の一致を待ち、MENU を開き直す。表示された段と音量を確認して `Start SIGNAL measurement` を1回押す。実際の POST の消音が確認されるまで PRE は発音しない。共通の AU render、VST3 continuous、AAX DAE のいずれかと停止位置が取れない場合は未認定のままにする。
7. 中断は `Stop SIGNAL measurement`。正常時は `Captured. Release after quiet` を待つ。隔離を維持し、余韻が消えたら `Release SIGNAL output after quiet` を押す。消音解除には新しい静かなブロックが必要。回収できない場合は証拠を保全し、解除済みと扱わない。
8. `Saved. Prepare next` の後だけ手順6〜7を繰り返す。安全確認4回（−60、−40、−20、指定上限）と独立した反復3回。各回で押下が必要。中断・欠落・漏れの場合は段を上げない。最後の `3 repeats saved. Review required` は収録終了を示す。

## 実機票と照合する証拠

書類フォルダの `Kirin Hypha U07Q/<試行UUID>/evidence.json` に、`commit`、`source`、`plan`、`run`、`stage`、`pin`、`pre`、`post`、`tap_a`、`tap_b` と各世代を置く。各経路の `os_build`、`architecture`、`executable`、`host_version`、`wrapper`（1 AU、2 VST3、3 AAX）、`rate_hz`、`buffer_frames`、`frames`、`channels`、`precision`（32/64）を読み比べる。buffer は担当者が確認した値で、DAW 画面と照合する。

終了時には同じ場所に `A.f32`、`B.f32`、`M.f32`（チャンネル交互、little endian、観測コピーは float32）と `callbacks.csv` を保存し、各 SHA-256 を JSON に記録する。CSV の event は 1 が PRE 書き込み、2 が POST 消音、4 が収録、6 が消音と収録。並びは役ごとなので render と tick_ns で照合する。JSON の *_first_frame は render 上の原点、*_ns は単調時計。途中で失った試行は部分記録しか残らない場合がある。64 bit の実出力のビット一致は別に確かめる。

A の中断操作ごとに、操作を受けた先頭ブロックと以後の試験成分を確認する。B は下流と分岐を確認し、A の結果で代用しない。押下前、発音中、余韻、解除後を区別する。時間の対応、正の対照、隔離経路を証明できなければ UNKNOWN。実機票の A・B が揃った組だけ、無処理、既知 EQ、コンプで M の同期・応答と3回のばらつきを審査する。承認前に製品の認定表へ転記しない。

主管の判定票に、実際に通った DAW・形式・OS・アーキテクチャ、設定、読み込まれた版、試行の照合、発音から解除・保存までの全段を残す。主管が承認した組だけ `measure_probe_qualification.rs` の `APPROVED_FAMILIES` に正規判定票の相対パスと、そのファイル実体の SHA-256 を加える。形式や OS の違う組を承認済みとして扱わず、未判定・不一致の負例も確認する。表のパスと SHA-256 は審査用で、製品が起動時にネット取得する情報ではない。

受取後の審査案作成は[受領の確認手順](qa/hypha-u07q-draft-receipt-intake-n879.ja.md)を参照してください。MacとWindowsの資料は共通の読取へ進みますが、実機判定と審査案、認定表への反映は別です。

同じ審査案から確認表・説明書・公開草稿を照合する[非公開プレビュー](qa/hypha-u07q-private-review-preview-n891.ja.md)には、実機認定や公開の操作はありません。

## 別の機械での追加試験

```sh
cargo test --locked -p kirin_measure --features u07q measure_probe
cargo test --locked -p kirin_hypha_ffi --features u07q u07q_tests
cargo clippy --locked -p kirin_hypha_ffi --all-targets --features u07q
cargo clippy --workspace --locked
cargo test --workspace --locked
cargo test -p kirin_hypha_ffi --test parity --locked --features native-test-support -- --ignored --test-threads=1
cargo test -p kirin_hypha_ffi --test pairing_candidates --locked --features native-test-support -- --ignored --test-threads=1
node --test scripts/updates/update_binary_slices.test.mjs
bash scripts/test_lightweight_contract.sh
```

parity と pairing_candidates は同じ条件で末尾を `-- --ignored --list` に替え、`grep -c ': test'` で対象件数も照合する。

### Windows x64 の Cubase VST3・Sonar VST3 での AUTO 確認

SIGNAL で確認した停止時計と、各回で POST の新しい消音証拠、ペア、戻り、増幅を検査する共通処理を根拠に、隔離検証用に AUTO の入口を開いています。Windows の模擬試験は連続処理を検査します。実機の SIGNAL の判定は独立した押下で得たため、AUTO の認定は各 DAW で別に行います。物理モニター、外部出力、送りを遮断し、POST 直後を独立して監視します。

1. AUTO全音量段で、−60 → −40 → −20 → −14 → −8 → −2 → 0 dBFS の各段の PRE 発音より前に POST が消音し、下流へ漏れないことを確認します。
2. AUTO連続測定では、本測定の押下は1回です。最初の7段の確認を引き継ぎ、項目ごとには繰り返しません。最終項目まで切り替え時も停止時計とペアが継続することを確認します。
3. AUTO中断・復帰では、コールバック欠落、測定中の停止、再準備を個別に起こし、PRE が止まり、余韻が消えてから通常の A が戻ることを確認します。
4. AUTO完走・保存では、右だけ鳴らす回を含め、完了件数、欠測、保存した内容と同じファイルの読戻しが一致することを確認します。
