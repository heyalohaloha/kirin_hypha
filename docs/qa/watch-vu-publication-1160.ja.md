# Hypha 1.1.60 の Watch VU 送信時刻

## 読み手との契約

macOS と Windows で Kirin OS へ出すファイルは同じ。通常の POST は従来の
`post.json`、高速の針は `.watch_owners/<owner>.vu.json` の v1。
別の提示時計で検証する大きなブロックの `.vu2.json` は v2 のままにする。
Windows の PRE 表示用共有メモリには今回の時刻を足さない。

通常の POST の一番外側に、任意の `vu_observation` だけを追加する。
`fast_vu_v2_contract.rs` の `POST_OBSERVATION_VERSION` は 3。
既存の読み手は知らない項目を無視し、これまで通り `signal_state` と
`meter_display` を読む。v1 の 1024 バイト、POST の 16384 バイトの上限を保つ。
項目を加えると上限を超える場合は従来の POST を送る。

|項目|意味|
|---|---|
|v|整数 3。項目がない場合と未知の版では従来の判定に戻る|
|seq|その所有者の tap の発行番号。active は同じ callback の v1 と同じ番号。間引きと同じ番号の POST 再送がある|
|state|active は有限で有効な mono または stereo の測定。inactive は host が明示した停止と Inactive がそろった callback|
|callback_at_ms|processBlock に入った時刻。64 bit 入力では float への計測用コピーより前。Unix ms|
|measured_at_ms|tap の計算が終わり、固定長の領域へ渡した時刻。停止では測定を閉じた時刻。Unix ms|

読み手は従来の場所、所有者、ホスト、セッション、世代、状態、鮮度の検証を保つ。
同じ所有者の同じ世代の中でだけ番号を比べる。再送で測定時刻を更新しない。
通常の POST と v1 は別々に置き換えるため、同じ番号が同時に読めるとは限らない。
番号の逆転、時刻の逆転、別の所有者、状態の不一致は新しい証拠にしない。
検証の時点で callback から 75 ms 以上、または経路の確認から 250 ms 以上なら
新しい測定として付けない。欠落、無音だけ、時刻不明、bypass、形式変更、
比較試聴、Blind、オフライン出力から停止を推定しない。

`meter_display.sampled_at_ms` は 300 ms 分の実際の測定にだけ付く。
測定窓がそろう前や停止時には null を保つ。停止時は従来の
`signal_state=inactive` も出す。新しい項目は tap の事実であり、300 ms の値の
代わりに使わない。新しい項目を読まない OS には、窓がそろってから通常の
測定時刻で継続を示せる。音声 callback 自体が途絶えた場合は停止時刻を作らない。

## 記録の採り方

検証専用の空ディレクトリを用意し、通常ファイル `allow-vu-trace` を置いて
`KIRIN_HYPHA_QA_VU_TRACE_DIR` にその絶対パスを設定して起動する。
所有者のファイルを置き換えた後に、音声以外のスレッドが記録する。
通常は無効。各出力は最大 4096 回で、印を外すと記録を止める。
失敗は VU の従来の `vu_skip_v1` などで確認する。失敗を送信成功に数えない。

各行はタブ区切り。ns は同一プロセス内の単調時計、ms は Unix 時刻。
音を出した装置や受信側の単調時計と直接引き算しない。

|ファイルと行頭|以降の列を左から順に記載|
|---|---|
|sender-PID-token.tsv の vu_dispatch_v3|owner、format、seq、v1 の sampled_at_ms、callback_ns、measured_ns、ahead 秒、検証済みの読取り ns、書込み開始 ns、flush 完了 ns、rename 復帰 ns、復帰直後 ms|
|post-PID-token.tsv の post_dispatch_v3|owner、format、seq、state、measured_at_ms、callback_ns、measured_ns、flush 完了 ns、rename 復帰 ns、復帰直後 ms、通常の meter_display.sampled_at_ms（欠落は 0）|

`node scripts/vu_dispatch.mjs <sender のファイル> <post のファイル>` は
この 2 種類を JSON Lines に変換する。ns は丸めないよう十進文字列で出す。
`stages` は入口から測定、worker 検出、符号化、書込み、通知までの各所要時間（ms）。
同じ owner、format、seq と sampled_at_ms を受信側の行と照合する。
前の測定終点はその callback_ns に round(ahead × 10⁹) を足す。
ファイル変更通知の原因になる rename の復帰時刻を送信側の上限にする。
受信側の通知処理や描画の時刻は別途計測する。

判定は callback から 118 ms 以内、直前の測定終点から 90 ms 以内。
停止・継続 POST は別に確認した最後の音から 32 ms 以内。境界値を含む。
`checkPair` には同じ計測の前後の VU、判定する POST、最後の音の時刻を渡す。
時刻や対応を証明できない場合は null。測定終点は予定した音声区間の末尾なので、
実機の音が鳴った時刻の証明には使えない。
