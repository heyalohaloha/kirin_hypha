# 未署名候補を手で通す

署名の前に同じ source の未署名候補で普通の操作を一度通す。公開 CI の待ち時間に実施できる。
この記録は署名済み候補の正式受入を代用しない。採用 source を直したら影響範囲を通し直す。
DAW の起動、挿入、操作、保存、再起動、書き出しはすべて担当者が手で行う。

## 準備

[build-only 入口](../hypha_build_entry.md)で未署名候補を作る。AAX は外部 SDK と開発用 host の条件を確認する。
未署名確認のために license の移動を要求しない。既存の公開版、session、設定を保全し、
同じ ID の複数候補を同居させず、読み込んだ path と候補 hash を run identity に一度記録する。
Windows は同じ source の未署名 factory artifact を使う。

## macOS AAX の差し替えと復元

[受入用の差し替え手順](aax_acceptance_swap.md)の `aax_swap.mjs` を使う。
候補と導入済みの PRE / POST を認証前に検査し、受入の導入から元への復元まで同じ管理者確認一回で行う。
すべての AAX host を終了して開始し、受入後にも host を終了してから復元する。
公開 PKG に権限調整の postinstall を追加せず、親 directory や他社 bundle の権限を変更しない。

## host ごとの通し

操作前に、1.1.59 で保存した Record の写しを含む試験用の保存場所を確認する。
作成時の記録で 1.1.59 の原本と写しの相対名・bytes・SHA-256 を照合する。`schema_version` だけでは作成した製品の版を特定できない。
同じ場所の全ファイルを下記の方法で手順1の前と手順6で収集する。AUTO の結果、WAV、証拠の出力先は別にする。

1. POST を先に挿し、PRE が無い表示を確認する。PRE を挿して組を選ぶ。
2. 普通の音を再生し、表示と音の経路を確認する。再生と録音を止め、開始できる構成で MEASURE → AUTO を実行する。
   完了後に「結果を保存」を押し、保存先を確認してもう一度「結果を保存」を押す。
   同じ名前の `.hyphameasure` と `.csv` を開き、結果の値と両ファイルの相対名・bytes・SHA-256 を残す。
   CSV の全データ行で `identity` の末尾が今回の `.hyphameasure` の SHA-256 と一致することを確認する。
   途中停止や片方だけの保存を完走・保存の合格に数えない。
   開始できない構成は理由を残し、対応する代表 host で保存を確かめる。通常音への復帰を確認する。
3. bypass と解除、停止と再開、seek を試す。直した時計・ループ・PDC の部分は fixRows に従って深く見る。
4. editor の開閉と resize を一度行い、session を保存する。DAW を終了し、別 process で開き直して組と値を確認する。
5. 20 秒以上の同じ区間を Hypha 無し／通常計測ありで各1本 offline 書き出しする。比較試聴は終了し、gain、dither、normalization、
   fade、tail、sample rate、channel、開始位置、長さを両方で揃える。非周期的な信号を含める。
   書き出しは別々の file にし、float64 を推奨する。float32 への丸めだけでは double の下位 bit の後退を捕まえられない。
6. 再生・停止・保存・開き直しと両書き出しを終えたら、1.1.59 の保存済み Record を1件読み、
   相対名と読めた値か表示文字を残す。画面の写しやファイル名だけでは判定しない。
   AUTO の2ファイルを再照合する。Record の保存場所全体を再収集し、前後の相対名・bytes・SHA-256 が
   全件一致することを確認する。追加・変更・消失は失敗。旧 Record を MEASURE や Drop Result に読み込ませない。

```bash
# 操作前。試験用の Record 保存場所だけを指定する。
node scripts/acceptance/collect_records.mjs /records /evidence/before
# 手順6。保存場所は同じまま、新しい出力先へ収集する。
node scripts/acceptance/collect_records.mjs /records /evidence/after
cmp /evidence/before/manifest.json /evidence/after/manifest.json
```

収集中の変更、リンク、既存の出力先は拒否する。空の一覧や収集失敗では保全を判定できない。
報告の note に「1.1.60 は新規の Record を作らない版。保存済みの Record は読むだけ。 1.1.60 creates no new Records. Saved Records are read-only.」と記す。

```bash
# PCM16/24/32、IEEE float32/64、対応する WAVE extensible を decoded sample ごとに比較。
# gain、整列、trim、許容差は一切適用しない。出力の保存先は新しい束の中を選ぶ。
PYTHONDONTWRITEBYTECODE=1 python3 scripts/acceptance/wav_null.py /exports/without.wav /exports/with.wav > /evidence/null.json
```

WAV 比較の exit 0 は同じ rate・channel・frame 数で全 sample の差が 0、非有限値が 0。
exit 1 は差または非有限値、exit 2 は不正／非対応／異なる geometry。差がある場合の latency は未確定なので
`latencySamples: null` とする。差が無い場合だけ固定した frame 位置での `latencySamples: 0` を報告する。
無音だけの一致は host latency の証明にならない。RF64 と圧縮 WAV は対象外で、通常 RIFF WAV へ書き出す。
JSON の hash は比較した WAV 自体に結ぶ。

Logic は Cycle → 周回 → Stop と停止再開、REAPER は loop と PDC、
Windows の停止型 bypass、AAX は読み込んだ path と host 固有の時計を担当者が確認する。
共通の流れは代表 host に寄せ、もう一方の OS は固有部分を確認する。

## REAPER の証拠収集

1.1.60 は凍結前に該当行の `evidenceMethods` が `manual`（未指定時の既定）であることを確かめる。
実際の DAW 名は REAPER と記す。通常の host 行に実測、独立した oracle、証拠の path と SHA-256 を残す。
候補、凍結、読み込んだ PRE / POST、実行環境、操作と再起動後の状態、音源と両出力の由来を独立に照合する。

light-v1 の計画にある host 行では、予定した各形式に `kind: "host-run"` を1件ずつ結ぶ。
`hypha-real-daw-run-v1` の observations に、DAW・OS・形式ごとに固有の host-log または audio を含める。
形式の基本行には host-run を付けない。凍結した期待値と必須の証拠種別はそのまま守る。

専用の `reaper_run.mjs` は同じ試行で新規 Record の開始・停止、確定時刻と PRE / POST の組を求める。
この版では実施できない。手動行には専用観測を別名でも添付しない。
既に `reaper` で凍結した行は専用観測と host-identity 各1件が必要なため保留し、方式を変更しない。

## 受入と記録の型

- 一行一束。複数行が同じ証拠 file を指してよい。identity（候補、OS、locale、host、path）は run の始めに一度。
- 人が hash を固める境目は候補、凍結、packages、最終公開物の四点。途中の実 file 照合は coordinator に任せる。
- 独立 review は host の通しの最後に一度。ケースごとの待ちを作らない。
- 二分進まなければ、操作、表示、状態、再開条件を一行に記録して次へ。調査は確認済み FAIL に絞る。
- 未実施を PASS にしない。全行の穴埋めや coverage 件数を完了条件にしない。
  本人の延期判断は凍結後に正式な owner-decision へ結び、定量的安全条件を緩めない。

正式受入の依頼には [雛形](acceptance_request_template.md)を使う。

### DAW・OS・機能を混ぜない

ひとつの受入行は、同じ採用候補の source／PRE・POSTの実体SHA、ひとつのOS・DAW実版・形式と機能、
同じ試行の開始・出力・終了・復元を指す。形式（AU・VST3・AAX Native）の試験や過去候補の実機原本は、
該当候補の実機欄にコピーせず対照欄に置く。DAW自体が無いプラットフォームは未実施と別に記す。

- LEVEL、SOUND、AUTO、SIGNAL、APP、VU、LISTEN、保存／Kirin OSでの再読は個別に閉じる。
- APPの選択と実受音、比較成立と通常音へ復帰を独立に確認する。
- 停止した信号測定の準備、実開始、終了、結果の保存を一つの表示から推定しない。
- 表示やファイル受渡しが成立しても、それだけでは数値精度・対応形式・全機能の合格にしない。
