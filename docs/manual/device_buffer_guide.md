# Where to find the device buffer / オーディオのバッファの確認先

<a id="device-buffer-en"></a>
## Read the buffer setting in the DAW

Use the **current device value in samples**, not an example, a processing block, or round-trip latency. If POST offers **MENU → Device buffer for AUTO and SIGNAL**, select that displayed value. If Hypha asks you to confirm again, re-read the DAW setting; do not select a number merely because a different processing size arrived. Pro Tools on Windows (1024) and Studio Pro on Mac (2048) can deliver a larger block while stopped; there Hypha accepts the DAW's value the first time and only notes the arriving size. Selecting a value does not start a measurement, confirm it can start, or establish that the two plug-ins receive the same processing.

| DAW | Where to read the value | Not the same thing |
|---|---|---|
| Logic Pro | Settings → Audio → **I/O Buffer Size**. | A stopped instrument track and Stereo Out are not equivalent. |
| REAPER | Preferences → Audio → Device; read the current device value. | Render block length is not the device setting. |
| Cubase | Studio → Studio Setup; open the actual ASIO device's Control Panel (macOS: the Core Audio device settings). [Steinberg](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/vst_system_link/vst_system_link_buffer_size_adjusting_t.html) | ASIO-Guard and its latency belong to a different part of processing. |
| Studio Pro / Studio One | Windows: Options → Audio Setup → Audio Device. Mac: Preferences → Audio Setup → Audio Device. Read **Device Buffer Size** (Studio One versions can say **Device Block Size**). [Fender Studio Pro](https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Set_Up_Your_Audio_Device.htm) | Process Buffer Size and Dropout Protection do not show this device value. |
| Cakewalk/Sonar | Edit → Preferences → Audio → Driver Settings. For a dedicated ASIO driver, look in its **ASIO Panel** if the value is shown there instead. [Cakewalk](https://help.cakewalk.com/hc/en-us/articles/360021858253-Troubleshooting-Latency-and-Audio-Dropouts-in-Cakewalk-Sonar) | Mixing latency in milliseconds and disk I/O settings are separate. |
| Live | Settings or Preferences → Audio. Windows ASIO devices may show the value in **Hardware Setup** rather than in Live's disabled selector. [Ableton](https://help.ableton.com/hc/en-us/articles/209770985-Changing-the-buffer-size-sample-rate-of-an-ASIO-audio-interface-Windows) | Overall Latency and Driver Error Compensation are not the buffer in samples. |
| Bitwig | Dashboard → Settings → Audio → **Block size** of the selected device. In Automatic, use only a numerical device value the screen actually shows. [Bitwig](https://www.bitwig.com/userguide/latest/the_dashboard/) | The value in milliseconds and Recording offset are different. |
| Pro Tools (Windows) | Setup → Playback Engine → **H/W Buffer Size** for the current engine. [Avid](https://kb.avid.com/pkb/articles/en_US/how_to/en429791) | A different playback engine or a past test value does not apply. |

If the field says 256 samples, use 256 for that device; it is not a recommendation or a substitute for a missing value. In REAPER, Logic or Pro Tools on Mac, do not look for a manual choice that Hypha does not offer. Follow the actual notice. If you want to measure audio that is playing, **SOUND** is a different mode.

<a id="device-buffer-ja"></a>
## DAWでオーディオのバッファの値を確認する

確認するのは、**現在の装置の設定値（サンプル数）**です。POSTのMENUに「AUTO・SIGNALのオーディオのバッファ」が表示された場合だけ、同じ値を選びます。選び直しを求められたら、DAWの設定をもう一度見ます。実際に届いた処理サイズが違っても、その値だけで選び直しません。停止中は、WindowsのPro Tools（1024）やMacのStudio Pro（2048）のように、大きいブロックが届くことがあります。その場合はDAWの値を1回選ぶと決まり、届いた大きさは下の行に出るだけです。値を選んでも、測定の開始やPRE・POSTの処理の一致を確認したことにはなりません。

| DAW | 値を確認する場所 | 混同しない項目 |
|---|---|---|
| Logic Pro | 「設定」→「オーディオ」の **I/O バッファサイズ**。 | 停止中の音源トラックとStereo Outは別です。 |
| REAPER | Preferences → Audio → Deviceで、現在のオーディオのバッファを確認します。 | 書き出しのブロックサイズとは別です。 |
| Cubase | 「スタジオ」→「スタジオ設定」（Studio Setup）。現在のASIO装置の「コントロールパネル」。MacはCore Audio装置の設定を確認。 [Steinberg 日本語](https://www.steinberg.help/r/cubase-pro/15.0/ja/cubase_nuendo/topics/vst_system_link/vst_system_link_buffer_size_adjusting_t.html) | ASIO-Guardと、そのレイテンシー。 |
| Studio Pro / Studio One | WindowsはOptions、MacはPreferencesから「オーディオ設定」（Audio Setup）→「オーディオデバイス」（Audio Device）。デバイスバッファーサイズ（Device Buffer Size。Studio Oneの版によってDevice Block Size）。 [Fender 日本語ガイド](https://fenderstudiopromanual.fender.com/ja/Content/Setup_Topics/Set_Up_Your_Audio_Device.htm) | 処理用のバッファとDropout Protection。個々の日本語UIラベルは対象版の画面で確認。 |
| Cakewalk/Sonar | 「編集」→「環境設定」→「オーディオ」→「デバイスの設定」（Driver Settings）。ASIOパネルに表示される機種はそちらを確認。 [Cakewalk 日本語](https://help.cakewalk.com/hc/ja/articles/41321725651993) | ミリ秒のレイテンシーとディスクI/O。 |
| Live | 環境設定のAudio。Windowsで欄が灰色ならオーディオインターフェースのHardware Setupに表示されることがあります。 [Ableton 日本語](https://help.ableton.com/hc/ja/articles/209770985) | 全体のレイテンシーとドライバーエラー補正。 |
| Bitwig | Dashboard → Settings → Audioで現在の装置の **Block size**。自動の場合は、画面に現在のサンプル数が表示される時だけ読みます。 [Bitwig 公式ガイド（英語）](https://www.bitwig.com/userguide/latest/the_dashboard/) | ミリ秒と録音オフセット。日本語ラベルは対象版の画面で確認。 |
| Pro Tools（Windows） | 「設定」→「プレイバックエンジン」（Playback Engine）で現在のエンジンの **H/Wバッファサイズ**（H/W Buffer Size）。 [Avid 日本語クイックリファレンス](https://resources.avid.com/SupportFiles/PT/PT_Quick%20Ref_2022.4_ja.pdf#page=14) | 別のエンジンや旧試行の値。 |

256サンプルは読み方の例で、推奨設定ではありません。REAPER、Logic、Mac版Pro Toolsでは、Hyphaが手動選択を案内しない場合に数を選ぶ必要はありません。再生中の音を測るときは別モードのSOUNDを使います。
