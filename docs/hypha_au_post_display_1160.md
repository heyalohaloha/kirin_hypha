# Hypha 1.1.60 で POST の表示が再生途中に途切れる経路

対象は `bcc39af06` の通常再生で、行番号は修正前のもの。
確認できている症状は FREQ 全体の描き直しで、他の画面の同時消去と Cycle オフは未確認。
Logic Pro 12.4 の発生時のコールバック記録はない。

## 第一候補と見分け方

第一候補は、**同じサンプルレートとチャンネル配置で AU を再準備したとき、画面が計測エンジンの交代と判断すること**。
この場合、入力が連続し、PRE との組も有効なまま、FREQ の曲線、平均の途中値、絶対履歴、Focus Trail、PEAK SLOW がまとめて消える。
SHARP、VU、SPACE にも同じ準備処理の影響が及ぶ。
LEVEL の累積値や MEASURE の確定結果まで一括で消す処理はこの分岐にはない。
SOUND の空欄は、同じ準備中にハンドルを読めない場合にも起きる。

- `docs/hypha_invariants.md:345,442-448` にある Logic Pro 12.2 の実測は、48 kHz で通常 1024、録音待機 128 フレームで、連続区間の project と render はブロック長に従って進む。
- `juce_shell/tests/live_compare/LogicCycleClockFixture.h:8-16,46-52` の Cycle オフの記録は 96 kHz、512 フレーム、遅延補償 4096 サンプルで、開始付近に 1 サンプルの差があり、PRE と POST は異なる位置を報告する。
- 選択トラックがライブ処理に入るなど、処理単位や順序が変わる場面は切り分けに使えるが、トラック選択で必ず再準備されるという実測はない。
- 実ブロック長が変わるだけなら前回の実長を使うため、直ちに区間は変わらない。
- 再生フラグの一時的な落ち込みや AU Reset も候補だが、安定再生中に Logic 12.4 がそれらを送った証拠はなく、単発の PRE 遅延や GUI の遅れだけでは FREQ 全体の消去を説明しにくい。

発生時に再準備の世代が変わらなければ、第一候補はその発生を説明しない。
その場合は、同じ時点の PRE と POST の再生フラグ、project と render の位置、実長、Reset、信号状態、POST と Δ の履歴番号を突き合わせる。
特に LEVEL の累積時間が実際にゼロへ戻る場合は、エンジンの再生成と Meter Session の RESET を先に確認する。

## 消去と停止の経路

表の J は `juce_shell/src/`、L はその下の `live_compare/`、F は `crates/kirin_hypha_ffi/src/`、M は `crates/kirin_measure/src/`。
AU は固定した JUCE `4f43011b9` の `modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm` で、追加パッチは別に示す。

### AU の呼出しと再準備

|きっかけ|表示への影響|根拠|
|---|---|---|
|Initialize、未準備状態での Reset、バイパス属性やオフライン属性の一部の切替|最大フレーム数を渡して再準備する。通常の Render は今回の実長で処理する|AU:174-187,208-227,702-739,1390-1462|
|Cleanup、処理の中断|Cleanup は準備済みの印を外す。releaseResources は Rust エンジンを保持する。コールバック停止が続けば信号の鮮度が切れる|AU:192-205,2097-2113、J/PluginProcessor.cpp:78-93|
|同一形式で再準備|VU と SPACE を初期化し、準備ごとに世代を進める。エンジン再利用でも次の表示更新で FREQ と SHARP の全スナップショットを消す|J/PluginProcessorFormat.cpp:31-36,50-68,78-87、J/HyphaVuLiveTap.h:22-30、J/HyphaSpaceLiveTap.h:37-44、J/WatchRequestProcessorApi.h:6-7、J/PluginEditorAnalysis.cpp:271-281,332-340、J/HyphaSpectrumComponent.cpp:382-430|
|レートやチャンネル配置が変わる、初回作成、再生成失敗|エンジンの作り直しで測定窓と表示元が変わる。Record で形式を保留した間は旧形式へ入力を渡さない|J/PluginProcessorFormat.cpp:78-142、J/ProcessorAudioCallback.h:254-258,302-317|
|準備済み AU の Reset|停止が明示された時だけ停止通知を出す。Reset 自体は時計の世代を進め、次の比較ブロックと SPACE の連続性を切る。再生中のシークにも使う|AU:208-216、`juce_shell/patches/0014-au-reset-transport-evidence.patch:19-33`、J/PluginProcessorContentTiming.cpp:91-106、J/PluginProcessorLiveCompareRealtime.cpp:43-81、J/HyphaSpaceLiveTap.h:60-96|

### 入力と Watch の再生区間

|きっかけ|表示への影響|根拠|
|---|---|---|
|再生停止、バイパス、再生情報の欠落|通常の Watch では非アクティブまたはバイパスになる。AU で有効な render 時刻だけ得られるときは信号の観測を続けられるが、ペアの証明は別に必要|J/PluginProcessorHostClock.cpp:34-80,103-114、J/PluginProcessor.cpp:26-45、J/ProcessorAudioCallback.h:94-100,162-185,213-222|
|音が途絶える|有音後は連続する 3 秒未満の無音を保つ。開始直後や区間が切れた直後の無音には保持する前の音がない|J/HyphaSignalStateContract.h:51-113、J/ProcessorAudioCallback.h:137-185|
|音声コールバックが止まる|heartbeat の判定窓は 400 ms。Watch で受理済みの入力を消費してから非アクティブへ移る。GUI タイマーの停止だけではこの条件を満たさない|M/measure_worker_idle.rs:13-24、M/measure_thread.rs:445-466、J/PluginProcessor.cpp:298-318|
|停止から再開、前回の開始位置＋実長と今回の位置が不一致、利用不能から復帰|Watch の区間が変わり測定窓を初期化する。再生継続中の 0 フレーム通知は Watch の端点を更新しない。測定側でも入力の不連続を検査する|F/transport_block_ffi.rs:15-21,35-68、M/measure_thread.rs:467-526,575-600,702-722|
|明示的な SIGNAL、A/B 比較の隔離、入力不備、容量超過|通常計測を休止するか入力を落とす。計測なしの通知では VU と SPACE を中断する|J/ProcessorAudioCallback.h:49-54,77-87,114-130,254-317、J/PluginProcessorMeasurementIngress.cpp:91-105、J/PluginProcessorPrecision.cpp:27-55|
|信号が Active 以外、または liveInputPresent が偽|FREQ は曲線と PEAK SLOW の時間を止め、PSB の有効表示を外す。再開時は新しい端点から平均を始める。停止通知だけで全履歴は消さない|J/PluginEditorMeter.cpp:77-80,141-146、J/PluginEditorAnalysis.cpp:244,281,347,360、J/HyphaSpectrumPsb.cpp:96-110、J/HyphaSpectrumComponent.cpp:109-137,217-236,336-349|

### PRE との照合と FREQ の再描画

|きっかけ|表示への影響|根拠|
|---|---|---|
|PRE の更新遅れ、選択した相手の不在、所有者や組の変更|PRE ファイルの Δ 判定は 5 秒以上で Stale、10 秒以上で NoPre。既存の結合を直ちに解除するとは限らない。選択先が一致しないと FREQ と TIME の比較先がなくなる|M/io_thread_post.rs:166-174、M/io_thread_post_delta.rs:441-450、M/io_thread_post_tick.rs:373-389、M/io_thread_post_analysis.rs:76-108,144-170|
|共有リングを読めない、所有者が閉じた、世代や時計差 K が変わった|同じ録音位置の証明が失効するか番号が変わる。Logic の専用照合は両側の実長と render 時刻差と出力遅延差の一致が必要。Cycle オフではループ範囲を無視し、直線再生の別の照合も許す|L/LiveCompareTimingPreparation.h:123-148、L/LiveCompareBlockClock.h:81-97、L/LiveCompareTimingWitness.h:278-305,340-355、L/PairedAnalysisClock.h:26-44,90-118|
|組の時計から単独の render 時計へ切替、証明失効、解析キューあふれ|POST 単独の観測が可能でも Δ は出せない。時計定義の変更や入力脱落で解析の世代が変わり、次の入力で解析窓を作り直す|J/PluginProcessorMeasurementIngress.cpp:107-125、F/optional_analysis_clock.rs:197-261、M/spectrum_runtime_ingress.rs:224-246,277-290、M/spectrum_runtime_worker.rs:146-152|
|連続位置から後退、前方へ移動、無効なサンプル|後退では窓を切って周回を進め、前方への飛びでは起点を作り直す。非有限値等も窓を無効にする|M/spectrum_runtime_assemblers.rs:78-96,132-141、M/spectrum_runtime_low_segment.rs:42-54,77-87|
|KHSPEC07 の周回証拠がない、片側だけ折り返す、起点や選択世代が変わる|前の Δ を新しい周回に持ち越さない。起点の組合せに応じ、新しい窓で比較を始めるか再要求する。両側の周回番号は前回からの進み方で照合する|M/spectrum_exchange_lap.rs:43-79、M/spectrum_exchange_post_join.rs:173-206,269-327,354-367|
|PRE 未着、要求切れ、POST 履歴の書込みと読取りが競合|要求期限と表示保持の上限は 1.5 秒。競合時は有効な POST 単独の履歴を残せても、確認できない Δ は外す。期限内でも時計失効が優先される|M/spectrum_exchange.rs:79-82、M/spectrum_runtime_exchange_read.rs:7-28、M/spectrum_exchange_post_join.rs:230-259、M/spectrum_exchange_view.rs:99-158,233-252|
|履歴の定義や世代変更、端点の後退、生成側で 50 ms を超える欠落|POST と Δ は別の系列番号を持つ。POST の番号更新で絶対履歴と PEAK SLOW を、Δ の番号更新で Focus Trail を消す。番号 0 だけでは履歴消去を決めない|M/spectrum_runtime_spectrum_history.rs:5,48-73、M/spectrum_difference_timeline.rs:96-123、J/HyphaSpectrumComponent.h:253-278|
|無効な最新値、レイアウト変更、再開、系列変更|有効な POST があれば残す。両方とも無効なら曲線の配列を空にする。再開時などは新しい測定値から描き直すが AVG の選択は別に保持する|J/HyphaSpectrumComponent.cpp:126-155,187-213,217-236,276-315,326-349|
|GUI の取得遅れ、読取り失敗|取得失敗だけなら更新を飛ばす。同じ既知の系列なら回復用の 8 枚を超える遅れだけでは AVG を初期化しない。系列番号のない旧経路は 50 ms 超の差も切れ目とする|F/spectrum_view_abi.rs:272-297、J/PluginEditorAnalysis.cpp:293-315、J/HyphaSpectrumComponent.cpp:238-315,336-349|

### 画面更新、復元、明示操作

|きっかけ|表示への影響|根拠|
|---|---|---|
|復元、ペア選択や解除、表示ページ変更|同じ見た目へ復元しても権限の番号が変わる。分析画面を消して取り直す。SHARP はペアの有無で絶対値と差分を切り替える|J/PluginProcessorState.cpp:78-86、J/PluginEditorAnalysis.cpp:74-89,128-143,271-281,332-340、J/PluginEditorMenu.cpp:307-309,331-333、J/PluginEditorPairPreview.cpp:105-107|
|FULL と LOW、チャンネル、M/S、PSB、表示対象の切替|解析条件の変更で FREQ を消去するか、保持した測定値から再表示する|J/HyphaSpectrumMidSide.cpp:79-105,144、J/HyphaSpectrumInteraction.cpp:73-85|
|非表示、最小化、BLIND、VU や Record の別表示|表示の要求や分析画面の更新を止める。非表示時は MEASURE の表示も退ける。Meter Session と Record は独立して継続する|J/PluginEditorLifecycle.cpp:50-89,103-112、J/PluginEditorAnalysis.cpp:201-245、J/PluginEditorMeter.cpp:71-76|
|LEVEL、TIME の読取り失敗、同じ測定の範囲を確認できない|LEVEL の集計は同じ有効なセッションで比較条件も同じなら一時的な競合時に 1 秒未満だけ前の表示を保てる。時間の逆行や別世代では保たない。TIME も独自に再取得する|J/PluginEditorObservatory.cpp:319-393、J/HyphaSessionCoverage.cpp:23-42、J/HyphaSessionPresentation.h:39-83|
|MEASURE の SOUND で読み取り競合、信号なし、試聴中、ステレオの最新時点を照合できない|その回の点列を空にする。ファイル結果と A/B 応答はそれぞれ別の表示条件を持つ|J/PluginEditorLifecycle.cpp:103-154、J/PluginProcessorService.cpp:34-47、F/time_measure_sound_ffi.rs:25-72,89-95|
|RESET の確定|Meter Session と Watch の表示を初期化する。AU Reset とは別の明示操作|J/PluginEditorMeterActions.cpp:4-40、F/meter_session_ffi.rs:31-44、M/meter_session.rs:417-439|

## 修正後の確認

同じ形式を再準備しても、ローカルの FREQ と SHARP は計測エンジンが同じなら保持する。
外部 Watch と読取り途中の世代確認は準備ごとに続ける。
AU の再生中は、直前の位置が得られた同じ形式の VU と SPACE も保持し、次の入力で各計器の連続性を確かめる。
POST の履歴が書込み中だった場合だけ、PRE の読取り後に一度、待たずに読み直し、同一系列で期限内の実測値を通常の照合に通す。
競合が続いた場合や時計の証明を失った場合に、古い Δ をつなぐことはしない。

### 自動試験

|確認する動作|試験名|
|---|---|
|AU の同形式再準備、VU、SPACE、レート変更、位置移動| `kirin_processor_wall_clock` |
|FULL と LOW の絶対値と Δ、GUI の取得遅れ、AVG、同形式再準備と実際の欠落| `kirin_au_analysis_stereo_zero_linear_product`、比較用に `kirin_content_analysis_stereo_zero_linear_product` |
|時計の回復、折り返し、Logic の実測位置の再生| `kirin_au_analysis_stereo_zero_recovery_product`、`kirin_logic_analysis_stereo_zero_cycle_freq_listen_product`、`kirin_logic_cycle_entry`、`kirin_logic_cycle_replay` |
|一時的な競合と時計失効、継続する競合、時差のある巻き戻し| `kirin_measure` の `au_post_publication_finishing_during_pre_read_keeps_the_exact_series`、`local_render_freq_holds_only_current_post_during_history_contention`、`exact_pair_resumes_after_a_staggered_backwards_seek_end_to_end` |

### Logic での判定

1. Intel Mac の Logic Pro 12.4 で対象 AU のパスとハッシュを確認し、48 kHz のステレオ WAV のトラックに PRE、Stereo Out に POST を置き、同じペアを選ぶ。
2. Cycle オフで先頭から問題の位置を越えて流し、まず操作せずに確認する。FREQ は AVG 10 秒で絶対値と Δ を別の通しで見て、曲線の急な追従、絶対履歴と PEAK SLOW の消失、Focus Trail の途切れがないことを確かめる。
3. 同じ箇所を LEVEL、TIME、SPACE、MEASURE の SOUND でも確認する。ページを切り替えた瞬間は判定から外す。選択トラックを替える試行は無操作の再生とは分ける。
4. シーク、Cycle の折り返し、停止後の再生を一つずつ試す。停止中の静止画は許し、新区間の実測値が出たら前区間の履歴を混ぜない。PRE を外したときは古い Δ を出さない。
