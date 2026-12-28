# DAW と Record の境界　1.1.60

出典の行は `314595641fd54721f56b81ee67164e69cae2855f` を指す。残した先は同じファイル名か、移動後の名前と関数で示す。M は `crates/kirin_measure/src/`、F は `crates/kirin_hypha_ffi/src/`、T は同 crate の `tests/`、J と U は `juce_shell/src/` と `juce_shell/tests/`。共通の行は模擬入力の契約で、個別ホストの受入結果は含まない。

|DAW・形式|挙動|出典 file:行|残した実装と試験|
|---|---|---|---|
|Studio One|停止中にも呼ばれる。音声を渡さない呼び出しで入力を増やさず、停止と明示終了を区別する|M/io_thread_pre.rs:1149、T/keep_stop_display.rs:200|F/audio_push_transaction.rs:44、T/record_stop_display.rs:195,201,222、M/io_thread_pre.rs:3272|
|共通・停止中の PRE|無音で表示の対応がまだ決まっていない場合も、収録対象を同名の別 PRE に替えない|F/keep_entry.rs:210–223|F/record_test_session.rs の LatchedPre と T/parity.rs の b140_inactive_record_latches_pre_for_delta_after_audio。試験用のペア確定で確認|
|AU 共通|transport 情報を得られなくても render 時刻は使える。時計だけで停止中の無音を pre-roll に入れない|J/ProcessorAudioCallback.h:224–229|同じ判定、U/processor_wall_clock_test.cpp:184,239,242 と M/record_take.rs の render_clock_fallback_never_exceeds_rendered_frames|
|Studio Pro 8 VST3|停止中の continuous time が位置と同じ値を繰り返す。2 回目で相対時計に切り替える|J/PluginProcessorHostClock.cpp:149|同じ時計判定と U/ProcessorClockWitnessCases.h:142|
|Cubase VST3|停止中でも進む時計と、位置とは違う所での flush は上記と区別する|U/ProcessorClockWitnessCases.h:172|J/PluginProcessorHostClock.cpp の mirrors と同試験|
|Logic AU|停止通知、固定位置と進む render 時刻を別に確かめる|U/ProcessorClockWitnessCases.h:3|J/PluginProcessorHostClock.cpp と同試験。停止中に処理されないトラックの案内は維持。周回と復帰は U/analysis_clock_au_test.cpp:10、U/live_compare/logic_cycle_entry_test.cpp:7 と logic_cycle_replay_test.cpp:2|
|同じホストの AU と VST3|別々に読み込まれた形式の DAW ID が一致しない場合がある。プロセスとプロジェクト、PRE・POST、世代、収録 ID で突き合わせる|M/io_thread_pre.rs:7–13、M/io_thread_post_record_ack.rs:317|M/io_thread_post_record_ack.rs の post_ack_generation_is_authorized と M/io_thread_post_record_ack_tests.rs:65。T/pairing_candidates.rs:274 はペアごとに停止まで確認|
|VST3 共通|bus が有効でも 0 frame が来る。PCM の予約も時間の加算もしない|J/ProcessorAudioCallback.h:348、T/keep_loop_host/callbacks.rs:196|同じ callback、F/pcm_push_ffi.rs:22,46,111,135。非空 null と寸法不正は heartbeat に数えない|
|Studio One|offline bounce でブロック長だけ変えて再 prepare する。Record を維持する|J/PluginProcessorFormat.cpp:139|J/PreparedFormat.h の decidePrepare、U/PreparedFormatContractTest.h:85|
|共通|rate・配置が変われば旧 Record の終了まで最新の要求を保留する|J/PluginProcessorFormat.cpp:163|同ファイルの applyHeldFormatIfRecordReleased、U/PreparedFormatContractTest.h:98|
|共通|再生フラグが立たない高速書き出しでも受理した先頭で epoch を切る。書き出し終了だけで閉じない|T/keep_stop_display.rs:51、M/record_take.rs:1275|F/audio_push_transaction.rs:132 の offline_capture_boundary と M/record_take_clock_capture.rs、T/record_stop_display.rs|
|共通|周回の後に offline 書き出しが始まる。書き出した区間と実時間の周回を混ぜない|T/keep_offline_after_loop.rs:156|M/record_take_promotion.rs、M/record_take_auxiliary_cut_tests.rs:325、T/record_offline_after_loop.rs|
|Logic・Studio One・Studio Pro|PPQ の丸めと遅延のある挿入点の周回境界を照合する|J/live_compare/RecordLoopWrapWitness.h:10|同じ判定と T/record_loop_wrap.rs の複数周回、T/record_pass_end_slots.rs の末尾。個々の時計は別に検証する|
|REAPER VST3|先読みの有無だけで PRE の先行量を決めず、時計と読める範囲を確認する|J/live_compare/ReaperTiming.h:10|同じ処理と U/live_compare/reaper_loop_entry_test.cpp:62,79、U/analysis_clock_reaper_test.cpp:9、U/live_compare/reaper_pdc_adapter_test.cpp:250。MEASURE の先読み判定は F/measure_product_load.rs:187|
|Pro Tools AAX|リミッターの先読みとホストの補償を区別する|U/AlignSessionProductTest.h:331|同試験と U/ChainMusic.h:140。時計の判定は U/analysis_clock_aax_test.cpp:27 と U/analysis_clock_content_test.cpp:9。測定入力の時計には試聴の補正を足さない|
|Cakewalk・Studio One|ホストが挿入を無効化しただけでも処理は止まる。パラメーターが変化しない場合も A/B の残音の確認を保留する|J/HyphaQueuedStartText.h:69–73|J/HyphaQueuedStartText.h:52 と U/output_ownership_test.cpp:169–182。パラメーター、無効化、offline を別々に検査|
|共通|bypass、呼出し断、停止を区別する。復帰後に古い証明を流用しない|F/signal_state_ffi.rs:81、F/w5_level_ffi_tests.rs:255|F/w5_level_ffi.rs:99、T/pair_resume_after_bypass.rs:74、U/ProcessorClockWitnessCases.h:96|
|共通|末尾を全て drain し、同じ世代の seal を待つ。前の印で完了させない|T/keep_stop_display.rs:212、M/record_ingress.rs:278|M/record_ingress_tests.rs:111,142、M/record_writer_seal_wait_tests.rs:42 と T/record_stop_display.rs|
|共通|MARK と NOTE は世代・最後に公開したブロック終端で記録する。遅れて届いた受領で新しい印を消さない|M/record_mark.rs:63、T/parity.rs:1901|M/record_mark.rs:213,228,257、T/parity.rs の post_mark_survives_flush_and_close_with_wav_sample_position|
|共通|通常入力は PRE・POST ともビット一致。停止中の復元を Record 開始に使わない|J/ProcessorAudioCallback.h:311、J/PluginProcessorState.cpp:101|U/local_blind_product_test.cpp:80,385、U/live_blind_product_test.cpp:239,402、U/AutomaticPairGuardFixture.h:341–353,446,466 と U/DoublePrecisionParityTest.h:293–329,344–356。AU・VST3・AAX の各形式を模した処理で 32/64 bit、空の呼び出しと直後の入力を検査|
|Studio One VST3|旧 nih-plug JSON と現在の JUCE XML を区別する。既知の識別子だけを移し、余分な属性や子要素を再保存しない|J/PluginProcessorState.cpp:251、F/legacy_nih_state.rs:39|同じ読込処理。F/legacy_nih_state.rs:153 と U/TestProcessorStorage.h:49,60、U/AutomaticPairGuardFixture.h:341–353|
|共通・復元後の PRE と POST|旧要求や受領通知が残っていても、停止・再生・バイパス・復帰で新たな収録を始めない。既に進行中の収録には、再起動後も同じセッションへの明示的な Stop が効く|M/io_thread_pre.rs:1135、M/io_thread_post_record_ack.rs:77|M/io_thread_pre.rs:974,3717 と M/io_thread_pre_pending_policy_tests.rs:52,102,112。POST は M/io_thread_post_record_ack_tests.rs:104,192|

製品の開始要求は F/lib.rs:819、M/io_thread_pre.rs:1135、M/io_thread_post_record_ack.rs:77 に集約されていた。通常の DAW 録音フラグ、測定、Record の状態機械、表示、終了、保存はそれぞれ別に扱う。テスト用の直接遷移を製品の操作には公開しない。
