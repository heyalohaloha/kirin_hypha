#include "HyphaJapaneseCatalog.h"

// The help line at 300% and above: the shorter versions of the hover helps (HyphaHelpLineText.h).
// Each fits its place in the footer at 300% in Japanese too (ObservatoryHelpLineCheck.h).
namespace hypha::i18n::catalog
{
namespace
{
const Entry entries[] = {
    // The whole footer row: the few helps too long for it.
    { "Click to hold; measurement continues. HOST ~ is the window end on the host clock, not project time.",
      u8"クリックで止めます（計測は続きます）。HOST ~はホストの時計での計測区間の終わりで、プロジェクト上の時刻ではありません。" },
    { "Copy the TP window end on the host clock (project or render clock)",
      u8"TPの計測区間の終わりを、ホストの時計（プロジェクトかレンダー）でコピーします" },
    { "DELAY: POST arrival minus PRE arrival in this band, ms; arrival is where the envelope rises through peak - 20 dB.",
      u8"DELAY：この帯域で音が始まる時刻の差（POST − PRE、ms）。開始はEnvelopeがPeak − 20 dBを上向きに越えた時刻です。" },
    { "ATT: the rise from 10 % to 90 % of the band peak, ms; one shorter than a period reads as an upper bound.",
      u8"ATT：帯域のPeakの10 %から90 %までの立ち上がり（ms）。1周期より短いものは上限で示します。" },
    { "REL: the fall from the band peak to peak - 20 dB, ms. >288 ms: still ringing where the tail ends.",
      u8"REL：帯域のPeakからPeak − 20 dBまでの時間（ms）。>288 msは計測区間の終わりでもまだ鳴っています。" },
    { "LEVEL: the band's peak envelope level; POST - PRE in dB when paired, dBFS otherwise.",
      u8"LEVEL：帯域のEnvelopeのPeakのレベル。ペアのときはPOST − PRE（dB）、それ以外はdBFSです。" },
    { "DELAY: POST minus PRE arrival of each recent hit as dots; the bar is the median.",
      u8"DELAY：直近の各打音の音が始まる時刻の差（POST − PRE）を点、中央値を棒で示します。" },
    { "ATT: POST minus PRE rise of each recent hit as dots; the bar is the median. The shade is one period.",
      u8"ATT：直近の各打音の立ち上がりの差（POST − PRE）を点、中央値を棒で示します。影は1周期です。" },
    { "Summary of the recent hits in this band: each lane's median and how many agree. Click a dot for that hit.",
      u8"この帯域の直近の打音のまとめ：各段の中央値と、同じ向きの打音の数。点をクリックするとその打音を表示します。" },
    { "This PRE predates bands: update PRE to compare the band. POST's own values are shown meanwhile.",
      u8"このPREは帯域に対応する前のバージョンです。PREを更新すると帯域を比べられます。それまではPOSTの値を表示します。" },
    { "Octave band %1: %2. Each hit is measured in this band on PRE and POST once its ring-out is over.",
      u8"%1のオクターブ帯域（%2）。PREとPOSTの各打音を、余韻が終わってからこの帯域で測ります。" },
    // The footer's own controls: the status at the left of the footer.
    { "80 ms: vertical shared, horizontal difference", u8"80 ms：縦は共通、横は左右の違い" },
    { "Match A to B over the latest 4 s", u8"直近4秒でAをBに合わせます" },
    { "MATCH is on. Press MATCH to turn it off", u8"MATCH中（MATCHを押すと外す）" },
    { "AUTO: A follows B. Press to turn MATCH off", u8"AUTO：AをBに合わせ続けています（押すと外す）" },
    { "MATCH at TP ceiling. Press to turn it off", u8"MATCHはTP上限（押すと外す）" },
    { "Finish Keep / Record before Blind", u8"Blindの前にKeep／Recordを終えてください" },
    { "Switch PRE and POST while the song plays", u8"曲を再生したままPREとPOSTを切り替えます" },
    { "Return POST to its normal level", u8"POSTを通常の音量に戻します" },
    { "Start a separate Version Blind trial.", u8"別のVersion Blindを始めます" },
    { "AUTO: PRE follows POST. Press to turn MATCH off", u8"AUTO：PREをPOSTに合わせる。押すと解除" },
    { "MATCH stopped at the true-peak ceiling", u8"MATCHはTPの上限で止まりました" },
    { "MATCH is on. Press to turn it off", u8"MATCH中（押すと外す）" },
    { "MATCH is off. Press to turn it on", u8"MATCHを外しています（押すと戻す）" },
    { "MATCH is off. Press MATCH to turn it on", u8"MATCHを外しています（MATCHを押すと戻す）" },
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
