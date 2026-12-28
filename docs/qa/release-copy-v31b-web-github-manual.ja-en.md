# Kirin Hypha 1.1.60 / 内部レビュー原稿（公開していません）

## 製品ページ
**音の変化を同じ区間で確かめる。** PREとPOSTを同じトラックの処理の前後に置き、SOUNDを開いて再生すると、両者の同一区間が確認できたときに、400 msの音量とその差を表示します。保存した結果を確認する入口はKirin OSの「Lens → Hypha → MEASURE結果を開く」です。

**Compare the same passage before and after processing.** Put PRE and POST on either side of the processing on one track, open SOUND and play. SOUND displays both momentary loudness readings and their difference when it has matched the same 400 ms from both sides. To reopen a saved result, use Lens → Hypha → Open MEASURE result in Kirin OS.

## GitHub Release / manual changelog

- **AUTO** AUTOが開始できないとき、説明が長ければグラフの場所にも表示します。
  If AUTO cannot start, a longer explanation can use the plot area.

- **macOS APP** アプリ選択の候補を、読み上げのボタンとして選べるようにしました。アプリ選択だけでは音を受け取ったことにはなりません。
  In the Mac app picker, app rows expose a button action to accessibility tools. Selecting an app is separate from receiving its audio.

- **REFERENCE** 比較音源が使えない理由が判明したときは、読み込み待ちとは区別して表示します。
  When a reason is known, Reference distinguishes an unavailable comparison source from one still loading.

- **日本語** 再生元の名前を含む日本語の案内を見直しました。
  Japanese messages that include the source name have been revised.

- **SOUND / VU** SOUNDの結果には測定元の情報が必要です。VUでは新しい測定に変わったときの表示を見直しました。
  A saved SOUND result needs source details. VU now distinguishes a new measurement from the preceding reading.

### v31f source確認分（内部原稿、最終実機照合前）
- TIMEで前の再生の最後の値を、いまの再生の値として表示しないようにしました。
  TIME no longer reuses the last value from an earlier playback run as the current value.

- Windowsでは、アプリ一覧を取得できなかった場合と、取得した一覧に比較候補がなく空だった場合を区別します。
  On Windows, the picker distinguishes a list that could not be read from a completed list with no eligible app.

- SOUNDの保存を選ぶまでに測定結果が変わっていた場合は、そのことを表示します。
  SOUND indicates when the displayed result changed before it could be saved.

- AUTOの保存では、JSONだけを保存した場合と、どちらのファイルも保存できなかった場合とで案内を分けます。
  AUTO distinguishes saving only the JSON from saving neither the JSON nor the CSV.

## Windowsインストーラー添付用（日本語／English、未配布）
Kirin Hypha 1.1.60（2ch）。使い方は同梱ガイドのPRE／POSTとMEASUREを参照してください。インストール後はDAWで読み込んだ版を確認してください。
Kirin Hypha 1.1.60 (stereo). See PRE/POST and MEASURE in the included guide. After installation, check which version your DAW actually loads.
※「同梱ガイド」は最終パッケージに現物がある場合のみ使用。ない場合は「製品ガイド」に差し替え。署名・アップグレード・共存・全DAW合格を意味しません。

## 公開担当への引継ぎ
候補原稿。掲載前に最終ビルドの実機結果・配布物・ダウンロード先を照合する。公式製品ページ／GitHub Release／Windowsインストーラーの既存経路用。配布物やリンクは作成していません。2ch版。5.1ch、全DAWの実機合格、署名・配布済み、APPを選んだだけで音が届くという主張は含めません。
