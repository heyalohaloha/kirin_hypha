#include "HyphaJapaneseCatalog.h"

namespace hypha::i18n::catalog
{
Section timeSnapshotSection() noexcept
{
    static const Entry entries[] {
        { "Latest Session input coverage is not confirmed; MAX TP is a confirmed lower bound and PLR is unavailable.",
          u8"再生の一部をまだ確かめていません。MAX TPは少なくともこの値、PLRはまだ決まっていません。" },
        { "Session values cover processed audio. The final analysis chunk is pending; MAX TP is a confirmed lower bound and PLR is unavailable.",
          u8"最後のわずかな音はまだ計算していません。MAX TPは少なくともこの値、PLRはまだ決まっていません。" },
        { "Waiting for corresponding PRE observation", u8"同じ時刻のPREの計測値を待っています" },
        { "PRE observation stopped; history held", u8"PREの計測が止まっています・履歴は残しています" },
        { "PRE and POST observations are incompatible", u8"PREとPOSTの計測値は比較できません" },
        { "Check PRE and POST formats. Without Cycle, allow 0.4 s for M and TP, or 3 s for S",
          u8"PREとPOSTの形式を確認。サイクルなしでM・TPは0.4秒、Sは3秒の一続きの音が必要です" },
        { "PRE observation unavailable", u8"PREの計測値を取得できません" },
        { "Waiting for corresponding observation", u8"同じ時刻の計測値を待っています" },
        { "Stopped; history held", u8"停止中・履歴は残しています" },
        { "Observation expired; history held", u8"新しい計測値が届いていません・履歴は残しています" },
        { "Observation unavailable", u8"計測値を取得できません" },
        { "PSR unavailable for this observation", u8"この計測値ではPSRを出せません" },
        { "Observed through %1 s", u8"計測済み：%1 sまで" },
        { "Work cannot preserve this observation; save the local PNG instead",
          u8"この計測値はKirin OSのWorkに保存できません。PNGで保存してください" },
        { "PSR = 400 ms sample peak minus 3 s loudness at one 100 ms point. PSR independently compares POST minus PRE when the same moment is verified; otherwise it shows the local PRE or POST observation. Waiting never substitutes POST.",
          u8"PSRは同じ100 msの、400 msのSample Peakから3秒のLoudnessを引いた値です。同じ時刻と確かめた値だけPOST − PRE、それ以外はPREかPOSTの値です。比較を待つ間の値をPOSTに置き換えません。全体表示とは別の値です。" },
        { "PSR history stops at its verified cutoff. Gaps and different runs are not connected.",
          u8"PSRの履歴は確かめた時刻までです。値の無い所や別の再生とは線をつなぎません。" },
        { "PLR/CORR follow main. TIME PLR: processed Session prefix at that completed 100 ms point; LEVEL: latest Session. PSR is independent.",
          u8"PLR/CORRは主表示と同じ。TIMEのPLRは処理済み100 ms刻みのSession値、LEVELは最新Session値。PSRは別計算。" },
        { "M, S and TP share one observation. The common time axis follows the local cutoff; a delayed PSR comparison does not stop POST history.",
          u8"M・S・TPは同じ計測の値です。PSRの比較を待つ間もPOSTの履歴は進みます。" },
    };
    return { "TIME snapshot", entries, sizeof (entries) / sizeof (entries[0]) };
}
}
