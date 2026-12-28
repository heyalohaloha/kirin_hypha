#include "HyphaJapaneseCatalog.h"

namespace hypha::i18n::catalog
{
Section timeSnapshotSection() noexcept
{
    static const Entry entries[] {
        { "I and PLR pending.", u8"I・PLRは未確定" },
        { "I, LRA and PLR pending.", u8"I・LRA・PLRは未確定" },
        { "LRA pending.", u8"LRAは未確定" },
        { "Bypassed. MAX TP is a lower bound.", u8"バイパス中。MAX TPは下限" },
        { "Bypassed. Final peak pending.", u8"バイパス中。最後のピークは未確定" },
        { "Checking DAW stop. MAX TP is a lower bound.", u8"DAWの停止を確認中。MAX TPは下限" },
        { "Checking DAW stop. Final peak pending.", u8"DAWの停止を確認中。最後のピークは未確定" },
        { "Final peak pending. MAX TP is a lower bound.", u8"最後のピークは未確定。MAX TPは下限" },
        { "Final peak pending.", u8"最後のピークは未確定" },
        { "Session result pending. MAX TP is a lower bound.", u8"曲の測定結果は未確定。MAX TPは下限" },
        { "Session result pending.", u8"曲の測定結果は未確定" },
        { "PLR pending.", u8"PLRは未確定" },
        { "I and LRA so far. PLR pending.", u8"I・LRAは途中まで。PLRは未確定" },
        { "Checking DAW stop. I and LRA so far. MAX TP is a lower bound.", u8"DAWの停止を確認中。I・LRAは途中まで。MAX TPは下限" },
        { "Checking DAW stop. I and LRA so far.", u8"DAWの停止を確認中。I・LRAは途中まで" },
        { "I and LRA so far. MAX TP is a lower bound.", u8"I・LRAは途中まで。MAX TPは下限" },
        { "I and LRA so far. Final peak pending.", u8"I・LRAは途中まで。最後のピークは未確定" },
        { "Waiting for corresponding PRE observation", u8"同じ時刻のPREの測定値を待っています" },
        { "PRE observation stopped; history held", u8"PREの測定停止（履歴を保持）" },
        { "PRE and POST observations are incompatible", u8"PREとPOSTの測定値は比較できません" },
        { "Check PRE and POST formats. Play continuously for 0.4 s for M and TP, or 3 s for S",
          u8"PREとPOSTの形式を確認。M・TPは0.4秒、Sは3秒、途切れずに再生します" },
        { "No PRE data. Check PRE", u8"PREの値なし。PREを確認" },
        { "Clocks not matched yet. Stop and play again", u8"時刻が未確認です。停止してもう一度再生します" },
        { "Clocks not matched yet. Compared from next lap", u8"時刻が未確認です。次の周で比較します" },
        { "Clocks not matched. Next lap or replay compares", u8"時刻が未確認です。次の周か再生し直しで比較します" },
        { "Waiting for corresponding observation", u8"同じ時刻の測定値を待っています" },
        { "Stopped; history held", u8"停止中（履歴を保持）" },
        { "No new readings; history kept", u8"新しい測定値なし（履歴を保持）" },
        { "Reading unavailable", u8"測定値は確認できません" },
        { "LUFS-S shows after 3 s of play", u8"LUFS-S は3秒の再生で表示" },
        { "PSR unavailable for this reading", u8"この値からPSRは求められません" },
        { "Observed through %1 s", u8"測定済み：%1 sまで" },
        { "Work cannot preserve this observation; save the local PNG instead",
          u8"この測定値はKirin OSのWorkに保存できません。PNGで保存します" },
        { "Times True Peak went over the limit in this window: ", u8"表示範囲で True Peak が上限を超えた回数：" },
        { "PSR is the highest True Peak minus LUFS-S, both over the same 3 seconds. PSR independently compares POST minus PRE when the same moment is verified; otherwise it shows the local PRE or POST observation. Waiting never substitutes POST.",
          u8"PSRは、同じ3秒の最大True Peak − LUFS-Sです。同じ時刻と確認した値だけPOST − PRE、それ以外はPREかPOSTの値です。比較を待つ間の値をPOSTに置き換えません。全体表示とは別の値です。" },
        { "No playback", u8"再生なし" },
        { "PSR history stops at its verified cutoff. Gaps and different runs are not connected.",
          u8"PSRの履歴は確認した時刻までです。値の無い所や別の再生とは線を結びません。" },
        { "The TRUE PEAK line is the highest value in the last 3 seconds. POST history goes on while PSR waits for its comparison.",
          u8"TRUE PEAKの線は直近3秒の最大です。PSRの比較を待つ間もPOSTの履歴は進みます。" },
    };
    return { "TIME snapshot", entries, sizeof (entries) / sizeof (entries[0]) };
}
}
