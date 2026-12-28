# 画面の日本語の言葉 / Japanese screen words

Kirin OS と Hypha は、画面の日本語を仕事の道具の言い方にそろえる（2026-12-25）。
Kirin OS and Hypha use one professional vocabulary for Japanese screen text.

- 釦・見出し・MENU・札は名詞で終える（「表示項目を編集」の形は可）。文は「です・ます」で短く 1 文。「ください」は使わない。
  Buttons, headings, menus and badges end in a noun. Sentences are short and polite (desu/masu), without "kudasai".
- 画面・計器・機能の名（LEVEL、TIME、MEASURE、SOUND、MATCH、LUFS-I、PRE、POST など）は英語のまま。
  Names of screens, meters and features stay in English.
- 安全の文は、短くしても注意の中身を落とさない。原因が分からない時に原因を言い切らない。
  Safety text keeps its whole warning. Do not state a cause that is not known.

| 使わない / avoid | 使う / use |
|---|---|
| 足す | 追加 |
| 外す | 解除（設定 / a setting）、除外（一覧 / a list） |
| 選ぶ、選び直す | 選択、再選択 |
| 作る | 作成 |
| 確かめる | 確認 |
| 比べる | 比較 |
| 測る、測り直す | 測定、再測定 |
| 読み直す | 再読み込み |
| もう一度〜（釦・札。文の中は可 / labels only） | 再〜、再試行 |
| まだ〜（釦・札。文の中は可 / labels only） | 未〜、〜はありません |
| ほかの（釦・札 / labels only） | その他の、別の |
| 聴く（釦・札 / labels only） | 試聴 |
| 使う | 使用 |
| 始める | 開始 |
| 止める、やめる | 停止、中止 |
| 消す、捨てる | 削除・解除、破棄 |
| 写す、写し | コピー |
| 鳴らす | 再生 |
| つなぐ | 接続 |
| 隠す | 非表示 |
| 探す | 検索 |
| 変える | 変更 |
| 測れる限界 | 測定限界 |
| 図、数字 | グラフ、数値 |
| 大きさ | 音量・LUFS（音 / sound）、サイズ（窓 / window） |
| 計測 | 測定 |
| 釦 | ボタン |
| くわしく、詳しく | 詳細 |
| ずっと | リセットまで |
| いちばん | 最大 |
| 音が来ていない | 入力信号なし、入力信号がありません。 |

検査 / check: `node scripts/check_japanese_ui_words.mjs`。例外は `scripts/japanese_ui_words_kept.tsv` に理由を付けて置く。
Exceptions go in that file, each with its reason.

同じ検査は、次の 2 つも落とす（表 `HyphaJapanese*` の英語と日本語の組を読む）。
The same check also fails on these two, reading the English / Japanese pairs of the `HyphaJapanese*` tables.

- 英語に有る DAW の名が日本語に無い。 / A DAW named in English is missing from the Japanese.
- 句点（。）の有無だけが違う文が 2 つ以上ある（英語の「.」の有無に合わせた組は除く）。 / Two sentences differ only by the Japanese full stop, unless their English differs the same way.
