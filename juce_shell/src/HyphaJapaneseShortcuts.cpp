#include "HyphaJapaneseCatalog.h"

namespace hypha::i18n::catalog
{
namespace
{
const Entry entries[] = {
    { "Press Return to choose a PRE", u8"Returnを押してPREを選択します" },
    { "Press Return to edit the PRE name", u8"Returnを押してPREの名前を編集します" },
    { "Start LISTEN first", u8"先にLISTENを開始" },
    { "MATCH first", u8"先にMATCHします" },
    { "Reset Meter Session?", u8"メーターの集計をリセットしますか" },
    { "Starts a new Meter Session and clears I, LRA, MAX, SONG and history. Saved results are unchanged.",
      u8"新しい集計を開始し、I・LRA・MAX・SONG・履歴を消去します。保存済みの結果は変更しません。" },
    { "Available in POST", u8"POSTで使用できます" },
    { "Close KEYS", u8"KEYSを閉じます" },
    { "Keyboard shortcuts", u8"キーボードショートカット" },
    { "Available in REFERENCE", u8"REFERENCEで使用できます" },
    { "Available in TIME", u8"TIMEで使用できます" },
    { "Available in C", u8"Cで使用できます" },
    { "Available in V", u8"Vで使用できます" },
    { "Available in C and V", u8"CとVで使用できます" },
    { "Available at 300%", u8"300%で使用できます" },
    { "Not ready. Check the REF status", u8"未準備。REFの状態表示を確認" },
    { "Nothing to choose", u8"選択できる項目がありません" },
    { "First in the list", u8"一覧の先頭です" },
    { "Last in the list", u8"一覧の末尾です" },
    { "LISTEN is on", u8"LISTEN中です" },
    { "A/B is on", u8"A/B中です" },
    { "Start BLIND first", u8"先にBLINDを開始" },
    { "POST is at its normal level", u8"POSTは通常の音量です" },
    { "Hear both sources first", u8"両方のSOURCEを聴いた後に使用できます" },
    { "Choose a Version in V", u8"VでVersionを選択すると使用できます" },
};
}

Section shortcutSection() noexcept
{
    return { "shortcuts", entries, sizeof (entries) / sizeof (entries[0]) };
}
}
