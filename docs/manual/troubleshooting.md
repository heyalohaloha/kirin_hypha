# Troubleshooting / 困ったとき

| Symptom / 症状 | Check next / 次に確認すること |
|---|---|
| No sound / 音が出ない | Use the [same-POST checklist](no_sound.md#no-sound-en). A changed screen does not prove audio has returned. / [音が出ないとき](no_sound.md#no-sound-ja)を確認します。画面の復帰と同じPOSTでの音の復帰は別です。 |
| Cannot start / 始められない | Follow the current message. Device buffer settings, observed processing size and readiness are distinct. SOUND measures a playing song, not a substitute stopped-test result. [Stopped measurement](measure_stopped.md) · [DAW device buffer](device_buffer_guide.md#device-buffer-en) / [停止中の測定](measure_stopped.ja.md)・[オーディオのバッファの確認先](device_buffer_guide.md#device-buffer-ja)：現在の案内を確認します。オーディオのバッファ設定値・実際の処理サイズ・開始可能の表示は別です。SOUNDは再生音の測定であり、停止中試験の結果にはなりません。 |
| Cannot find a source / 比較相手が出ない | Check the selected PRE or the APP list, as appropriate. Listing or selection does not establish received audio. [PRE/EN](pairing.md) · [APP/EN](reference.md) / [PRE/日本語](pairing.ja.md)・[APP/日本語](reference.ja.md)：対象に応じてPREの選択またはAPP一覧を確認します。一覧にあること、選ぶこと、音が届くことは別です。 |
| Cannot save / 保存できない | Check which mode and result you have. Use Save result only when available, then verify the resulting file before opening that file in Kirin OS. [EN](screen_and_keys.md#measure-in-post) / [日本語](screen_and_keys.ja.md#measure-sound-ja)：測定モードと対象結果を確認します。「結果を保存」が表示されたら保存先の実ファイルを確認し、その同じファイルをKirin OSで開きます。 |
| Choose device buffer / オーディオのバッファを選択 | Pick the same value with **Choose device buffer**. Keep playback stopped. The setting alone does not confirm stopped processing. [DAW device buffer](device_buffer_guide.md#device-buffer-en) / 「オーディオのバッファを選択」で、同じ値を選びます。再生は止めたまま。設定値だけでは停止中の処理は確認できません。[オーディオのバッファの確認先](device_buffer_guide.md#device-buffer-ja) |
| PREPARE SOURCE LEVEL IN KIRIN OS / 音源の音量が未解析 | Prepare the source level in Kirin OS. A stays live. / Kirin OSで音源の音量を解析します。音はAのままです。 |
| Save not completed / 保存が完了しない | Check folder access and free space. / 書き込み権限と空き容量を確認します。 |
| Work connection changed. Not attached; save from MENU. / Workとの接続が変わり、未添付です。MENUから画像を保存できます。 | Save the image from MENU. Connect from Kirin OS. / MENUから画像を保存します。Kirin OSから接続します。 |
| Setup could not check the older copy / 旧版を確認できず導入が止まった | Keep the Setup log and ask this computer’s administrator to review it. [Installation](installation.md) / セットアップのログを残し、このパソコンの管理者に確認します。[インストール](installation.ja.md) |
| No value / 値が出ない | A dash or missing value is not zero. Before comparing, verify the precise PRE and a common time interval. [EN](observation_domains.md) / [日本語](observation_domains.ja.md)：欠測はゼロではありません。比較するときは、選んだPREと同じ測定区間を確認します。 |

For a current AUTO estimate, an interruption, or the earlier runs in a saved result, see [AUTO progress](auto_progress.md#auto-progress-en).
AUTOの残り時間、途中終了、保存済みの以前の試行は、[AUTOの進み方と保存済みの履歴](auto_progress.md#auto-progress-ja)で確認します。

[Ten first-time stumbles and screen messages](trouble.md) · [初めての人がつまずく 10 個と画面の表示](trouble.ja.md)
