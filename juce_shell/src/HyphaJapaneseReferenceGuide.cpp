#include "HyphaJapaneseCatalog.h"

// The REFERENCE page's guide (HyphaReferenceGuide.cpp): the next step while V and C cannot be heard,
// what A, B, C and V are, where each stands, and the reason a source not ready yet gives on hover and
// after a click. Headings ask politely; the rows are short.
namespace hypha::i18n::catalog
{
namespace
{
const Entry entries[] = {
    // The next step.
    { "Open Kirin OS", u8"Kirin OSを開いてください" },
    { "SOURCE READ DEFERRED / OPEN REFERENCE IN HYPHA", u8"音源の読込みを保留中／HyphaのREFERENCEを開く" },
    { "Open REFERENCE in Hypha", u8"HyphaのREFERENCEを開いてください" },
    { "The selection is kept. Open this view to prepare the source.", u8"選択は保持しています。この画面を開くと音源を準備します。" },
    { "Receiving from Kirin OS", u8"Kirin OSから受け取っています" },
    { "Play the song in your DAW", u8"DAWで曲を再生してください" },
    { "Register a Version of this song in Kirin OS",
      u8"Kirin OSでこの曲のVersionを登録してください" },
    { "Play A or choose a Version for V", u8"Aを再生するか、VのVersionを選ぶ" },
    { "No CHECK SET for C in Kirin OS", u8"Kirin OSにCのCHECK セットがありません" },
    { "Choose a source for %1 in Kirin OS", u8"Kirin OSで%1の音源を選んでください" },
    { "Aligning V with A", u8"VをAに位置合わせしています" },
    { "Play another passage to align V", u8"Vを合わせるため、別の箇所を再生してください" },
    { "Preparing %1", u8"%1を準備しています" },
    { "Kirin OS's Reference sets were not read", u8"Kirin OS の Reference のセットを読めませんでした" },
    { "The source of %1 changed", u8"%1の音源が変わりました" },
    { "The format of %1's source changed", u8"%1の音源の形式が変わりました" },
    { "%1's source could not be opened", u8"%1の音源を開けませんでした" },
    { "%1's source is unavailable", u8"%1の音源を使えません" },
    { "The saved choice for %1 is gone", u8"%1に保存していた選択がありません" },

    // Why.
    { "Versions and References registered in Kirin OS arrive here automatically.",
      u8"Kirin OSに登録したVersionとReferenceが、ここに自動で届きます。" },
    { "B: Reference song / C: Check source / V: another Version of this song",
      u8"B：Referenceの曲 ／ C：Checkの音源 ／ V：この曲の別Version" },
    { "V plays another Version of the song you are playing, registered in Kirin OS.",
      u8"Vでは、Kirin OSに登録した、再生中の曲の別Versionを鳴らします。" },
    { "AUTO finds it while A plays, or choose it in V / VERSION above. V plays another Version of the song you are playing.",
      u8"Aを再生するとAUTOが見つけます。上のV / VERSIONからも選べます。Vは再生中の曲の別のVersionを鳴らします。" },
    { "C compares A with a section of a CHECK SET song, or of a first Reference set song if it has none.",
      u8"CはCHECK セットの曲（曲が無ければ1位のReferenceのセットの曲）の区間をAと比べます。" },
    { "Add songs to a CHECK SET in Kirin OS to compare with A.", u8"Kirin OSのCHECK セットに曲を追加してAと比べます。" },
    { "Choose a source in Kirin OS to compare its section with A.", u8"Kirin OSで曲を選び、その区間をAと比べます。" },
    { "Keep playing. V must be a Version of the song you are playing.",
      u8"再生を続けてください。Vには、再生中の曲のVersionを選びます。" },
    { "This passage repeats in V. Play a part that occurs only once.",
      u8"この部分はVの中で繰り返し出てきます。一度だけ出てくる部分を再生してください。" },
    { "This takes a moment.", u8"少しお待ちください。" },
    { "B plays the Reference songs you rank for Hypha in Kirin OS.",
      u8"B は、Kirin OS で Hypha に出した Reference の曲を鳴らします。" },
    { "Prepare it again in Kirin OS. A stays live.", u8"Kirin OSで準備し直してください。音はAのままです。" },
    { "Verify it in Kirin OS. A stays live.", u8"Kirin OSで確認してください。音はAのままです。" },
    { "Check the source file in Kirin OS. A stays live.", u8"Kirin OSで音源のファイルを確認してください。音はAのままです。" },
    { "Choose the source again. A stays live.", u8"音源を選び直してください。音はAのままです。" },
    { "Update Kirin OS and Hypha to the same release.", u8"Kirin OSとHyphaを同じリリースに更新してください。" },
    // 断られた理由ごとの段階（2026-10-18）。知らない理由はコードで言う。
    { "STEREO SOURCE ON A MONO TRACK", u8"MonoのトラックにStereoの音源" },
    { "USE A STEREO TRACK", u8"Stereoトラックを使う" },
    { "Stereo source on a mono track", u8"MonoのトラックにStereoの音源があります" },
    { "%1's source is stereo and this track is mono", u8"%1の音源はStereoで、このトラックはMonoです" },
    { "A stereo source plays on a stereo track. A mono source plays on either. A stays live.",
      u8"Stereoの音源はStereoのトラックで鳴らせます。Monoの音源はどちらでも鳴らせます。音はAのままです。" },
    { "SOURCE RECORD DOES NOT MATCH", u8"音源の登録情報が合いません" },
    { "Source record does not match", u8"音源の登録情報がファイルと合いません" },
    { "%1's source record does not match its file", u8"%1の音源の登録情報がファイルと合いません" },
    { "SOURCE RECORD NOT READ", u8"音源の登録情報を読めません" },
    { "Source record not read", u8"音源の登録情報を読めません" },
    { "%1's source record was not read", u8"%1の音源の登録情報を読めませんでした" },
    { "Update Kirin OS and Hypha to the same release. A stays live.",
      u8"Kirin OSとHyphaを同じリリースに更新してください。音はAのままです。" },
    { "SOURCE NOT USABLE IN HYPHA", u8"Hyphaでは使えない音源" },
    { "SEE THE REASON CODE", u8"理由のコードを確認" },
    { "Not usable in Hypha", u8"Hyphaでは使えません" },
    { "Not usable in Hypha (%1)", u8"Hyphaでは使えません (%1)" },
    { "%1's source is not usable in Hypha", u8"%1の音源はHyphaでは使えません" },
    { "The reason is not available. A stays live.", u8"理由を確かめられませんでした。音はAのままです。" },
    { "Reason code: %1", u8"理由のコード：%1" },
    { "REASON CODE %1", u8"理由のコード %1" },
    { "NO REASON CODE", u8"理由のコードなし" },
    { "Publication not read", u8"公開データを読めません" },
    { "%1's Reference publication was not read", u8"%1のReferenceの公開データを読めませんでした" },
    { "Publish it again in Kirin OS. A stays live.", u8"Kirin OSで再公開してください。音はAのままです。" },

    // A, B, C and V, and where each stands.
    { "Your mix, live from the DAW", u8"今のミックス（DAWの音）" },
    { "A Reference song, from Kirin OS", u8"Reference の曲（Kirin OS から）" },
    { "A Version of this song, from Kirin OS", u8"この曲のVersion（Kirin OSから）" },
    { "The source of a Check, from Kirin OS", u8"Checkの比較音源（Kirin OSから）" },
    { "Playing", u8"再生中" },
    { "Stopped", u8"停止中" },
    { "Ready", u8"準備完了" },
    { "Register a Version in Kirin OS", u8"Kirin OSでVersionを登録" },
    { "Play A or choose a Version", u8"Aを再生かVersionを選ぶ" },
    { "Add songs to a CHECK SET in Kirin OS", u8"Kirin OSでCHECK セットに曲を追加" },
    { "Choose a source in Kirin OS", u8"Kirin OSで音源を選ぶ" },
    { "Ready when the DAW plays", u8"再生すると使えます" },
    { "Aligning with A. Keep playing", u8"Aに位置合わせ中。再生を続ける" },
    { "Play another passage", u8"別の箇所を再生" },
    { "Preparing", u8"準備中" },
    { "Check the source in Kirin OS", u8"Kirin OSで音源を確認" },
    { "Prepare the source again in Kirin OS", u8"Kirin OSで音源を準備し直す" },
    { "Update Kirin OS and Hypha", u8"Kirin OSとHyphaを更新" },
    { "Verify the source in Kirin OS", u8"Kirin OSで音源を確認し直す" },
    { "Choose again", u8"選び直す" },
    { "Press A, B, C or V to switch audio and open its page. "
      "The audition level is shown while listening.",
      u8"A・B・C・Vを押すと、聴く音が切り替わり、それぞれの画面が開きます。試聴中の音量は下に表示します。" },

    // A B, C or V not ready yet, on hover and after a click.
    { "B: %1", u8"B：%1" },
    { "V: %1", u8"V：%1" },
    { "C: %1", u8"C：%1" },

    // LISTEN while B, C or V in REF holds the output for more than 3 s (HyphaReferenceAuditionRecoveryText.h).
    { "B plays from REF: press A there to listen", u8"REFのBを再生中。REFでAを押すと戻ります" },
    { "C plays from REF: press A there to listen", u8"REFのCを再生中。REFでAを押すと戻ります" },
    { "V plays from REF: press A there to listen", u8"REFのVを再生中。REFでAを押すと戻ります" },
    { "B plays now. Press A in REF to hear PRE.", u8"今はB。REFでAを押すとPREに戻ります。" },
    { "B plays now. Press A in REF to hear POST.", u8"今はB。REFでAを押すとPOSTに戻ります。" },
    { "C plays now. Press A in REF to hear PRE.", u8"今はC。REFでAを押すとPREに戻ります。" },
    { "C plays now. Press A in REF to hear POST.", u8"今はC。REFでAを押すとPOSTに戻ります。" },
    { "V plays now. Press A in REF to hear PRE.", u8"今はV。REFでAを押すとPREに戻ります。" },
    { "V plays now. Press A in REF to hear POST.", u8"今はV。REFでAを押すとPOSTに戻ります。" },
};
}

Section referenceGuideSection() noexcept
{
    return { "reference guide", entries, sizeof (entries) / sizeof (entries[0]) };
}
}
