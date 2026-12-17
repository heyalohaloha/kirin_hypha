# Hyphaの統合ビルド入口

## 検証用プラグインをすぐ作る

toolchainを用意した作業checkoutで、日常のGUI / DSP確認用なら次の1コマンド。
MacはPRE/POST × AU/VST3 Universalの4本、WindowsはPRE/POST × VST3 x64の2本を作る。
AAX SDK、署名認証、iLok USB / Cloud、公証、CI、公開操作は不要。
公開CIと未署名診断buildはRust stableを使う。正式配布producerは、同梱するruntime通知に
対応する固定版を製造前とfreeze時に照合する。診断buildの成功を正式配布のruntime証明としない。

```bash
node scripts/build_hypha.mjs --without-aax
```

これはAAXを**明示的に外すローカル検証専用**の選択肢。通常の全format buildは既定のまま維持する。
AAXも含めた検証は、後述の`--sdk PATH --license-confirmed`の1コマンドで6本／4本を作る。
全format版と出力/cacheを分離するため、既存のAAX成果物や正規署名物を上書きしない。
再確認だけなら`node scripts/build_hypha.mjs --without-aax --verify-only`で、再buildしない。
配置・DAW起動はこのscriptで自動実行しない。**通常のPro Tools用AAX検証だけはPACE署名が必要**であり、
未署名AAXを使える診断hostと区別する。詳細は[署名入口](aax_build_signing_entry.md)。

## 公開までの入口との違い

**ビルドからHPアップまで**は同じscriptの`--release` modeを使う。
[全工程の入口](hypha_release_entry.md)で、署名・公証、3チャネル配布物、受入gate、英日HP反映と
公開物再取得までを一連の作業として扱う。本書のbuild-only modeは診断用に残す。

MacとWindowsで使う入口は **`node scripts/build_hypha.mjs`**。
共通Rust coreとJUCE shellを同じCMake graphでビルドする。formatごとにDSPを複製しない。
READMEとAGENTS.mdから本入口へ案内する。Claude用CLAUDE.mdはAGENTS.mdをimportし、指示の別コピーを作らない。
import方式の根拠は[Claude Code公式の共有手順](https://code.claude.com/docs/en/memory#share-one-file-with-other-coding-tools)。

|実行OS|作るformat|CPU|本数|
|---|---|---|---|
|macOS|AAX / AU / VST3|全bundleがx86_64 + arm64 Universal|PRE / POSTで6本|
|Windows|AAX / VST3|x64|PRE / POSTで4本|

AUはApple platform用。Windowsのx64をUniversal Binaryと呼ばない。
現在のAvid Windows要件は64-bit Intelで、Hyphaの既存AAX SDK / 検証経路もx64。
Windows ARM64 / Arm64Xの生成・host対応は本入口の合格範囲に含めない。

## 事前条件

Node、Git、CMake、Rustと、pinned JUCE submoduleの初期化が必要。
MacではXcode toolchainとRustの`x86_64-apple-darwin` / `aarch64-apple-darwin` targetを用意する。
WindowsではVisual Studio Build Tools 2022のC++ / Windows SDK、Git Bash、Rust MSVC x64を用意する。
SDKの取得、ライセンスへの同意、toolchainのinstallを本scriptが無断で行うことはない。
既存の承認済みJUCE patchだけは、正規scriptで適用・照合してからbuildする。

## 1コマンドで作る

次のコマンド例はrepository rootから実行する。
scriptを絶対pathで呼び出した場合は、現在のdirectoryにかかわらずscript自身が属するcheckoutを使う。
SDKはrepository外へ置く。ライセンス確認は毎回明示する。

```bash
# Mac: 6本。Windowsでも同じCLIで、そのOS用4本を作る。
node scripts/build_hypha.mjs --sdk /absolute/external/aax-sdk-root --license-confirmed
```

Windowsの例（PowerShell、Visual Studio Build Tools 2022 / Git Bash / Rust MSVC / CMake / Nodeが必要）:

```powershell
node scripts/build_hypha.mjs --sdk C:\absolute\external\aax-sdk-root --license-confirmed
```

SDKの非秘密pathを`KIRIN_AAX_SDK_PATH`へ設定済みなら`--sdk`を省ける。
pathをrepositoryにhard-codeしたり、PACE / Apple / eSigner認証値を本入口へ保存したりしない。

```bash
# コマンド構成だけを確認。build / CI / signing / 機器操作は実行しない。
node scripts/build_hypha.mjs --sdk /absolute/external/aax-sdk-root --license-confirmed --dry-run

# 保存した結果のhash・CPU・version・sourceを再確認。再ビルドしない。
node scripts/build_hypha.mjs --verify-only
```

別候補を分けるときは`--build-id name`、並列数は`--jobs N`。
他のビルドと並行する場合は`CARGO_BUILD_JOBS=1`と`--jobs 1`を指定する。
正式Mac producerも`CARGO_BUILD_JOBS=1 CMAKE_BUILD_PARALLEL_LEVEL=1`で並列数を制限できる。
macOSでは外側を`taskpolicy -b -d throttle nice -n 15`で実行すると子processも低優先度になる。
更新通知の鍵は`--update-public-key KEY`で明示する。既定は空で、以前のCMake cacheに鍵があっても
毎configureで空へ戻す。承認済みRSA-2048/65537の正規公開鍵だけを受け付け、全role/formatの
実binary内digestとMac plistを照合し、`hypha-build.json`へ記録する。鍵の違うmanifestは再利用しない。
この個別buildの鍵入力は、正式なWindows候補を作れることを意味しない。現在の正式なWindows
経路は空の鍵だけを受け付ける。Windowsを含む公開の制約は[release入口](hypha_release_entry.md)に従う。
`--platform windows --dry-run`でMacからWindows用計画だけを確認できる。
実ビルドは各OSで実行し、MacからWindows binaryを生成したとは報告しない。

## 出力と安全性

全formatの出力は`target/hypha-build/macos-universal/`または`target/hypha-build/windows-x64/`。
`--without-aax`の出力はそれぞれ`macos-universal-no-aax/` / `windows-x64-no-aax/`へ分離する。
各roleの`KirinHypha{PRE,POST}_artefacts/Release/<format>/`へbundleを生成する。
選択した全bundle（既定6本／4本、`--without-aax`では4本／2本）の存在、サイズ、実binaryのCPU、
versionを確認した後だけ`hypha-build.json`を出す。選択modeの異なるmanifestを再利用しない。
manifestにはsource commit / B / modified state、JUCEのcommitと実bytesを含む変更fingerprint、各binaryのhashを残す。
ビルド中にsourceが変わった場合は成功扱いにしない。

- Rust FFIはMacで各CPU一度、Windowsでx64一度。CMake configure / buildは各OS一組。
- 通常はincremental build。無条件のclean-first、重複CI、署名のやり直しは行わない。
- 同じoutputの並行操作はlockで拒否する。別checkoutや別build-idは別output。
- 既存の署名済みoutputは上書きしない。旧正規build directory、installed plug-in、公開pkgを触らない。
- 完了manifestがあるだけでは足りない。`--verify-only`はhashと現在のsourceを再照合する。

### macOS で JUCE の公開名を確認する

通常ビルド、`--verify-only`、公開工程の `verifyMac` は、PRE・POST の各形式で
`nm -arch <CPU> -gU` を実行する。定義済みの外部名に小文字の `juce` が一つでもあれば失敗する。
AU の入口 `_JuceAUFactory` は大文字の J で始まるため対象外。型情報以外の名前が大量に出たら、
まず shell 内で `OBJCXX` を有効にしていないか調べる。

JUCE 7.0.12 では、次の三つの多相型に限って x86_64 で型情報（`__ZTI`）と型名（`__ZTS`）が
弱い外部定義として残った。行番号は `juce_shell/JUCE/` の固定コミット `4f43011b9` に対するもの。

- `modules/juce_core/native/juce_Network_mac.mm:394,400,602` の `URLConnectionState` は
  `API_AVAILABLE(macos(10.9))` 付きで、内部の `DelegateClass` も同じ可視性になる。
- `modules/juce_gui_basics/native/accessibility/juce_Accessibility_mac.mm:52,59` の
  `AccessibilityElement` は `API_AVAILABLE(macos(10.10))` 付き。

`juce_shell/CMakeLists.txt:21,270` は C・CXX で JUCE のプラグインを作り、
`extras/Build/CMake/JUCEUtils.cmake:1312-1314,1463-1465` は各形式と共通コードの可視性を hidden にする。
Apple Clang 17 でこの設定のまま三つの型を模した最小例のアセンブリを比較すると、
availability 属性の有無で x86_64 の公開 RTTI は 6 件から 0 件に変わり、arm64 はどちらも 0 件だった。
Apple arm64 の ABI は、通常なら既定可視性の弱い RTTI を hidden にして型名ポインタの最上位ビットに
非一意の印を付ける（macOS SDK の `usr/include/c++/v1/typeinfo:143-165,175-181`）。

`juce_shell/CMakeLists.txt:584-586` の既存の非公開指定は Rust 側の二つの名前だけを対象にする。
そこで `juce_shell/cmake/U07Q.cmake` 冒頭の製品用分岐で、Apple の各形式の最終リンクに
`-unexported_symbol` を加え、JUCE の型情報と型名を各バンドル内に留める。
JUCE 本体の宣言、プラグインの入口、Windows、単一 CPU で試す U07Q は変更しない。

各実行ファイルを手で再確認する場合は、`root` を対象のビルド先に合わせる。
各行の末尾が 0 で、AAX なしなら 8 行、ありなら 12 行になることを確かめる。

```bash
(
  set -eo pipefail
  root=target/hypha-build/macos-universal-no-aax
  for file in "$root"/KirinHypha{PRE,POST}_artefacts/Release/*/*/Contents/MacOS/"Kirin Hypha "*; do
    for arch in x86_64 arm64; do
      count=$(nm -arch "$arch" -gU "$file" | awk '/juce/ {n++} END {print n+0}')
      printf '%s %s %s\n' "$file" "$arch" "$count"
    done
  done
)
```

## Native試験の保存先と監視

### 共通ビルドとrelease-sourceの分割

`bash scripts/test_release_source.sh`は全検査を順に実行する。CIでは同じ入口を
`--phase checks`（軽量検査とclippy）、`--phase rust`（通常Rust試験・CPU予算・ABI・xtask）、
`--phase ffi`（件数を照合したignored suite）、`--phase native`（native buildとCTest）に分ける。
`--list-phases`で一覧、`--plan`で実行予定を確認できる。planは検査成功を表さない。
軽量契約の`ci_build_structure.test.mjs`が全実行と各phaseのコマンド列、CI matrixと集約条件を照合する。
既存の必須チェック名`release source contract (macos)`は、全phase成功時だけ成功する。

Nativeの`KirinNativeTests`はconfigure済みの全試験実行ファイルとcompile-only targetを一つの
依存グラフでbuildする。`cmake --build BUILD --target KirinNativeTests --parallel 2`で実行する。
Windowsの`KirinWindowsPreflight`はそれにPRE/POST VST3を加え、後続の検証工程で再buildしない。
公開・署名・実host受入を代用するtargetではない。`CMAKE_BUILD_PARALLEL_LEVEL`と
`CARGO_BUILD_JOBS`で各compilerの並列数を指定し、時間に敏感なCTestは直列のままとする。

単独native試験のJUCE moduleは、standalone等の定義ごとに静的ライブラリへまとめる。
共通の製品ソースもcompile定義・options・features・include・linkの組が一致する場合に共有する。
ページ試験hookやtransport注入の定義が異なるソース、PRE/POST、試験時計付きprocessor、
format wrapperは別のcompile条件を維持する。JUCEの`INTERFACE_SOURCES`は実行ファイルへ
再伝播させず、header用のusage requirementとlink依存だけを渡す。
根拠は[CMakeのPRIVATE依存](https://cmake.org/cmake/help/latest/command/target_link_libraries.html)と
[JUCEのmodule target](https://github.com/juce-framework/JUCE/blob/7.0.12/docs/CMake%20API.md)を参照。

Native phaseではCTestの全登録と選択の照合に加え、生成したbuild target一覧と
実際の`compile_commands.json`を検査する。試験ごとのJUCE／製品ソース再compileや
出荷targetへの試験定義の漏入を検出する。試験件数、除外理由、再試行方針、下記の保存先監視と
パス予算は共有ライブラリ化やjob分割で変えない。

### 保存先と監視

Native試験を有効にしたconfigureにはNode.jsも必要。CTestは全試験に保存先用の
`KIRIN_HYPHA_TEST_STORAGE_ROOT`と`kirin_real_storage` fixtureを付ける。
RustとJUCEのGuide／Reference／Recovery／Capture Work／Appearanceは、このrootの同じ
platform別`home`配下を使う。独自fixtureも環境変数を消さず、自分のrootへ替え、
HOME／APPDATA／LOCALAPPDATA／TMPDIRを同じ配置へ揃えてからworkerを起動する。
macOSのJUCEはHOMEだけの変更には従わない。環境変数が未指定または空なら製品の既定場所は従来どおり。
指定rootが書けない場合は実フォルダへfallbackしない。明示的なtransport引数・試験用overrideは優先する。

`kirin_native_storage_guard_setup` / `cleanup`はOSが返す実ホームのDocumentsと
Application Support内のKirin OSを読み取りだけで確認する。WindowsではDocumentsと
Roaming/Local AppDataを対象にする。保存先全体を監視し、明示したElectronのcache・
ブラウザ保存物、Kirin OSのconfig.jsonと数字形式のatomic一時ファイル、folder-scanだけを除外する。Referenceの共有、Recordと予約、identity／licence、
Appearance、未知のpathも監視する。除外名をHyphaのnative sourceが参照した場合は不合格となる。
size、mtime、ctime、symlink情報をbuild内の`real-kirin-os-before.json`へ控えて比較する。
除外の親だけは時刻とsizeを比較せず、除外対象しか持たない通常の親は初回作成・削除も許容する。前後で消えるlockの作成・削除を完全には保証できない。
音声ファイルの内容を読み直すバックアップではない。存在しない保存先は作らない。
読み取り失敗も不合格となり、setup失敗時はnative本体を実行しない。cleanupは試験失敗時にも走る。

`ctest -R`による部分実行にも監視は自動で付く。fixtureを除外するオプションや実行ファイルの
直接起動ではこの監視を代用できない。同じbuildで複数のCTestを同時起動せず、必要ならbuildを分ける。
OSだけが書く枝の更新は、実アプリの稼働中も合否に影響しない。Hyphaも書ける同じpathを
他のprocessが更新した場合は不合格となる。snapshotから書いたprocessは特定しない。
監視は変更を検出するもので、OSの書き込み禁止や実データの自動復元は行わない。
除外一覧・source監査と前後比較の限界は[保存先監視の契約](native_storage_guard.md)を参照する。

`kirin_storage_paths_*`は実フォルダへ書く前に保存先を照合し、環境変数／個別fixture、
未指定／空の既定値（path読取りのみ）、相対path、書けないrootとPRE／POSTのlease作成・削除を確認する。
`kirin_live_publication_PRE_storage-only` / `POST_storage-only`は共有メモリ不要で、worker起動前の
保存先と両roleのpresence/capabilityの作成・終了時削除を検証する。監視自体の異常系は
`kirin_native_storage_guard_contract`が使い捨てデータだけで検証する。

試験用rootはbuild内の`t`、個別sandboxは`s-<PID>`とする。製品の保存先とplatform別の
相対配置は変更しない。processor fixtureの未指定instance IDも短いopaque IDに揃える。
明示ID・保存stateから復元したIDは保持し、製品のID生成は変えない。`kirin_path_budget`も全native試験の必須CTest fixtureであり、
`kirin_native_path_budget_cleanup`が残存ツリーと削除前の相対path記録を検査する。
fixtureのディレクトリ削除は`TestPathBudget.h`を通し、Rustが作ったfileも削除前に記録する。
読み取り・記録失敗は合格にせず、symlinkの参照先へは進まない。

全platformで、相対pathをWindows CIの`juce_shell/build-windows/t`配下へ投影する。
UTF-16単位で259文字を上限とし、40文字の余裕とJUCEの`_temp<8桁>`の13文字を確保する
（一時名分を含め219文字以下）。macOSの試験用`home/Library/Application Support/Kirin OS`だけは、
製品と同じWindows配置（`plugin_data`は`home/AppData/Local/Kirin OS`、それ以外はRoaming）へ
対応させる。他の相対pathは短縮せず、報告には元の相対pathを残す。
結果は件数、最長値、長い相対pathを出す。`path-ledger`は失敗・中断時の証跡を保持するため、
setupで過去の記録を消さない。古い失敗記録を除いて再検証するときは、別のbuildを使うか、
対象buildの停止を確かめてfixture用の`t`と`path-ledger`だけを整理する。

原子的な保存は`AtomicFile.h`の短い同階層一時名を使う。最終filename、保存内容、rename、
各writerの権限・flush・lockの契約は維持する。`kirin_atomic_file`は内容、失敗、並行保存、
後片付けを検査する。`kirin_atomic_file_boundaries`だけは意図的に長い独立fixtureを作り、
246・247・249・259文字で実際に保存・置換する。既存の243文字のPreset adoption試験も
同じ境界fixtureへ移し、同一receiptの再送・競合・書込み失敗の検査を維持する。
これは通常fixtureの予算内合格には数えない。
予算検査自身の超過・破損・失敗後cleanupの試験は`kirin_native_path_budget_contract`で実行する。
境界の根拠は[Windowsのpath上限](https://learn.microsoft.com/en-us/windows/win32/fileio/maximum-file-path-limitation)、
同階層の置換と後片付けは[JUCE TemporaryFile](https://docs.juce.com/master/classjuce_1_1TemporaryFile.html)、
部分実行と失敗後の実行順序は[CTest fixture cleanup](https://cmake.org/cmake/help/latest/prop_test/FIXTURES_CLEANUP.html)を参照する。

## ビルドと製品化を分ける

この入口は**未署名のローカル診断ビルド**。iLok USBやCloudの移動は不要。
AAXは未署名を明示的に許す診断hostだけで使える。通常のPro Toolsでのloadは保証しない。
JUCEのMac ad-hoc signatureが付く場合も、Developer ID / PACE署名済みとは扱わない。

署名・公証・installer / pkg / zip・実host受入・公開は`--release` mode内の独立gate。
この出力を署名／配布factoryへ任意に差し込まない。承認済みのclean-source経路を使う。
正本は[署名入口](aax_build_signing_entry.md)と[3チャネルRunbook](ls_release/kirin_hypha_ls_runbook.md)。
既存の`build_juce_universal.sh`、`build_aax_universal.sh`、`build_aax_windows.ps1`の
署名・配布契約を維持する。producer変更後はprivate factoryのscript hash allowlistを再レビューし、
承認済みのexact sourceへ揃えてから正式署名する。

## 根拠と自動試験

- [Apple Audio Unit](https://developer.apple.com/documentation/audiotoolbox/incorporating-audio-effects-and-instruments)
- [Avid Pro Tools要件](https://kb.avid.com/pkb/articles/en_US/Knowledge/Pro-Tools-System-Requirements)
- [Microsoft Arm64Xの別ABIと対応条件](https://learn.microsoft.com/en-us/windows/arm/arm64x-pe)
- [CMake CLI](https://cmake.org/cmake/help/latest/manual/cmake.1.html)

SDK・認証・機器に依存しない自動試験:

```bash
node --test scripts/build_hypha.test.mjs
```

この試験は軽量source gateにも含める。fixture成功と実ビルド、署名、実host受入は別証跡とする。
