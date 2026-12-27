#include "HyphaJapaneseCatalog.h"

// The help line at 300% and above: the shorter versions of the footer controls' helps (HyphaHelpLineText.h).
// Each fits its place in the footer at 300% in Japanese too (ObservatoryHelpLineCheck.h).
namespace hypha::i18n::catalog
{
namespace
{
const Entry entries[] = {
    // Shorter versions the footer row used before it grew to show the full help (2026-12-27), and the bands.
    { "Click to hold; measurement continues. HOST ~ is the window end on the host clock, not project time.",
      u8"表示を固定。測定は続きます。HOST ~は区間の終わり。" },
    { "Click to hold. HOST ~ is the window end on the host clock, not project time.",
      u8"表示を固定。HOST ~は区間の終わりで曲の位置ではない。" },
    { "REL: the fall from the band peak to peak - 20 dB, ms. >288 ms: still ringing where the tail ends.",
      u8"REL：帯域のPeakからPeak − 20 dBまでの時間（ms）。>288 msは測定区間の終わりでもまだ鳴っています。" },
    { "This PRE predates bands: update PRE to compare the band. POST's own values are shown meanwhile.",
      u8"このPREは帯域に対応する前のバージョンです。PREを更新すると帯域を比較できます。それまではPOSTの値を表示します。" },
    { "Octave band %1: %2. Each hit is measured in this band on PRE and POST once its ring-out is over.",
      u8"%1のオクターブ帯域（%2）。PREとPOSTの各打音を、余韻が終わってからこの帯域で測定します。" },
    // The footer's own controls: the status at the left of the footer.
    { "80 ms: vertical shared, horizontal difference", u8"80 ms：縦は共通、横は左右の違い" },
    { "Key %1", u8"キー %1" },
    { "Match levels and compare", u8"音量を揃えて比較試聴します" },
    { "Match PRE and POST on the chosen range", u8"選択した範囲で音量を揃えます" },
    { "Match A to B over the latest 4 s", u8"直近4秒でAをBに合わせます" },
    { "MATCH is on. Press MATCH to turn it off", u8"MATCH中（MATCHを押すと解除）" },
    { "AUTO: A follows B. Press to turn MATCH off", u8"AUTO：AをBに合わせ中（押すと解除）" },
    { "MATCH at TP ceiling. Press to turn it off", u8"MATCHはTP上限（押すと解除）" },
    { "Finish Record before Blind", u8"Blindの前にRecordを終えます" },
    { "Switch PRE and POST while the song plays", u8"曲を再生したままPREとPOSTを切り替えます" },
    { "Return POST to its normal level", u8"POSTを通常の音量に戻します" },
    { "Start a separate Version Blind trial.", u8"別のVersion Blindを開始します" },
    { "AUTO: PRE follows POST. Press to turn MATCH off", u8"AUTO：PREをPOSTに合わせる。押すと解除" },
    { "MATCH stopped at the true-peak ceiling", u8"MATCHはTPの上限で止まりました" },
    { "MATCH is on. Press to turn it off", u8"MATCH中（押すと解除）" },
    { "MATCH is off. Press to turn it on", u8"MATCH解除中（押すと戻す）" },
    { "MATCH is off. Press MATCH to turn it on", u8"MATCH解除中（MATCHで戻す）" },
    { "Match PRE to POST over the latest 4 s", u8"直近4秒でPREの音量をPOSTに合わせます" },
    { "Listen to PRE at the MATCH level", u8"MATCHの音量でPREを聴きます" },
    { "Listen to PRE, the input of this chain", u8"このチェーンの入力、PREを聴きます" },
};
}

Section helpLineSection() noexcept
{
    return { "helpLine", entries, sizeof (entries) / sizeof (entries[0]) };
}
}
