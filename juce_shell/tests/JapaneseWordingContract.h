#pragma once

#include "../src/HyphaJapaneseCatalog.h"
#include "../src/HyphaLanguage.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
// User-facing distinctions: a sound source, a listening position, a measured interval,
// and a button to press. Check rendered translations, including substituted values.
inline void verifyJapaneseWording()
{
    const char* const cases[][2] {
        { "A SPAN", u8"Aの区間" },
        { "RESET A SPAN", u8"Aの区間リセット" },
        { "A span: 10 s", u8"Aの区間：10 s" },
        { "Loaded v1.2.3", u8"読み込んだバージョン：v1.2.3" },
        { "AUTO at TP ceiling: A 2.0 dB quieter", u8"TPの上限まで合わせました：Aの音量がまだ2.0 dB小さい" },
        { "AUTO at 24 dB: A 2.0 dB quieter", u8"AUTOの上限（24 dB）：Aの音量がまだ2.0 dB小さい" },
        { "AUTO at 24 dB: A 2.0 dB louder", u8"AUTOの上限（24 dB）：Aの音量がまだ2.0 dB大きい" },
        { "AUTO 6 dB from MATCH: A 2.0 dB quieter", u8"AUTOの上限（MATCHから6 dB）：Aの音量がまだ2.0 dB小さい" },
        { "AUTO 6 dB from MATCH: A 2.0 dB louder", u8"AUTOの上限（MATCHから6 dB）：Aの音量がまだ2.0 dB大きい" },
        { "AUTO at TP ceiling: PRE 2.0 dB quieter", u8"TP上限まで調整：PRE音量はまだ2.0 dB小さい" },
        { "AUTO at 24 dB: PRE 2.0 dB quieter", u8"AUTO上限24 dB：PRE音量はまだ2.0 dB小さい" },
        { "AUTO at 24 dB: PRE 2.0 dB louder", u8"AUTO上限24 dB：PRE音量はまだ2.0 dB大きい" },
        { "AUTO 6 dB from MATCH: PRE 2.0 dB quieter", u8"MATCH比6 dB上限：PRE音量はまだ2.0 dB小さい" },
        { "AUTO 6 dB from MATCH: PRE 2.0 dB louder", u8"MATCH比6 dB上限：PRE音量はまだ2.0 dB大きい" },
        { "B: Reference song / C: Check source / V: another Version of this song",
          u8"B：Referenceの曲 ／ C：Checkの音源 ／ V：この曲の別Version" },
        { "CHOOSE ANOTHER VERSION", u8"別のVersionを選択" },
        { "CHECK THE VERSION, THEN PRESS V", u8"Versionを確認してVを押します" },
        { "PLAY A, THEN PRESS V", u8"Aを再生してVを押します" },
        { "MOVE INSIDE VERSION, THEN PRESS V", u8"Versionの中へ移してVを押します" },
        { "PRESS V", u8"Vを押す" }, // Compact one-line status, not the full recovery instruction.
        { "A STAYS AT -4.2 dB", u8"Aは-4.2 dBのままです" },
        { "C LIMIT +3.3 dB / 5.8 dB BELOW A", u8"C上限+3.3 dB ／ Aより5.8 dB小さい" },
        { "LOWER A 4.3 dB TO LISTEN", u8"Aを4.3 dB下げて試聴" },
        { "A stays live until ready. Press A to cancel.",
          u8"準備が整うまで音はAのままです。Aを押すと取り消せます。" },
        { "A was not lowered. Press the role again.",
          u8"Aは下げていません。もう一度同じボタンを押せます。" },
        { "KIRIN OS CANNOT FIND THE FILE / CHECK THE FILE IN KIRIN OS",
          u8"ファイルが見つかりません ／ Kirin OSでファイルを確認します" },
        { "SOURCE RECORD DOES NOT MATCH", u8"音源の登録情報が合いません" },
        { "SOURCE RECORD NOT READ", u8"音源の登録情報を読めません" },
        { "SOURCE FORMAT CHANGED", u8"音源の形式が変わりました" },
        { "THIS PASSAGE REPEATS IN V", u8"この箇所はVに何度も出てきます" },
        { "Choose a prepared listening position for this audition.",
          u8"この試聴で使用する、準備済みのCue（聴く箇所）を選択します。" },
        { "Some Kirin OS sets were not read. Update Kirin OS and Hypha.",
          u8"Reference のセットの一部を読めませんでした。Kirin OSとHyphaを更新します。" },
        { "Checks of this CHECK SET from Kirin OS. Choosing one keeps the song.",
          u8"Kirin OSから届いたCHECK セットのCheckの一覧。曲はそのままCheckを替えます。" },
        { "Balance: A over the chosen window, the chosen song or target, and the set's range, at B's level.",
          u8"Balance：選択した区間のA、選択した曲か目標、セットの範囲。Bは再生時の音量で並べます。" },
        { "MEASURING", u8"測定中" },
        { "FORMAT HELD / STOP RECORD", u8"記録を停止して音声形式を変更" },
        { "SLOWER 2 ms", u8"2 ms遅い" },
        { "ATTACK 2 ms FASTER", u8"立ち上がりが2 ms速い" },
        { "Next hit", u8"次の打音" },
        { "Waiting for publication", u8"結果の反映待ち" },
        { "Within RES", u8"測定できる細かさの範囲内" },
        { "Mean in dB; identical participants for PRE and POST. Set changes break lines and fill.",
          u8"dBで平均。PREとPOSTは同じ打音の組。組が変わる所で線と塗りを切ります。" },
        { "First 30 ms RMS minus body RMS.", u8"最初の30 msのRMS − その後のRMS。" },
        { "POST arrival minus PRE arrival in this band.", u8"この帯域でPOSTが届いた時刻 − PREが届いた時刻。" },
        { "Work cannot preserve this observation; save the local PNG instead",
          u8"この測定値はKirin OSのWorkに保存できません。PNGで保存します" },
        { "PRE timing is not confirmed", u8"PREとPOSTのタイミングを確認できません" },
        { "The PRE loop occurrence is not verified", u8"PREがループの何周目か確認できていません" },
        { "Checking loop timing; POST plays", u8"ループのタイミングを確認中（今はPOST）" },
        { "Sources revealed; keep comparing", u8"結果を表示しました。そのまま比較できます" },
        { "Reveal the sources without an answer", u8"回答せずに答えを表示します" },
        { "The previous capture is still releasing its resources.",
          u8"前の取り込みを終えている途中です。少し待ちます。" },
        { "Another audition took the output.", u8"出力が別の試聴に移りました。" },
        { "Capture attached to Work", u8"画像をWorkに添付しました" },
        { "PRE is multi-mono: insert it as stereo", u8"PREはマルチモノです。ステレオで挿します" },
        { "Hypha v1.2.3 available; open PRE / POST for downloads",
          u8"Hypha v1.2.3があります。PRE／POSTメニューで入手できます" },
        { "HELD", u8"HOLD中" },
        { "Guide retained", u8"Guideを保持" },
    };
    auto valid = true;
    for (const auto& pair : cases)
    {
        const auto english = juce::String::fromUTF8 (pair[0]);
        const auto actual = i18n::translate (english, i18n::Language::japanese);
        if (actual != juce::String::fromUTF8 (pair[1])
            || i18n::translate (english, i18n::Language::english) != english)
        {
            std::cerr << "Japanese wording: " << english << " -> " << actual << '\n';
            valid = false;
        }
    }
    // Scan every rendered Japanese catalog entry, not comments or persisted keys.
    // Playback-view tracking still follows the playhead; it is not level matching.
    for (const auto& section : i18n::catalog::sections())
        for (std::size_t index = 0; index < section.count; ++index)
        {
            const auto& entry = section.entries[index];
            const auto english = juce::String::fromUTF8 (entry.english);
            const auto japanese = juce::String::fromUTF8 (entry.japanese);
            const bool oldName = japanese.containsIgnoreCase ("preset")
                || japanese.contains (juce::String::fromUTF8 (u8"参照"))
                || japanese.contains (juce::String::fromUTF8 (u8"Aの窓"));
            const bool oldLevel = japanese.contains (juce::String::fromUTF8 (u8"追従"))
                && ! english.containsIgnoreCase ("Home follows");
            const bool oldFollow = english.containsIgnoreCase ("FOLLOW A")
                && japanese.contains (juce::String::fromUTF8 (u8"同期"));
            if (oldName || oldLevel || oldFollow)
            {
                std::cerr << "Superseded Japanese wording: " << english << " -> " << japanese << '\n';
                valid = false;
            }
        }
    // All fixed toasts keep their full UTF-8 text in the engine's 128-byte buffer.
    const auto notices = i18n::catalog::noticeSection();
    for (std::size_t index = 0; index < notices.count; ++index)
    {
        // Shown only by the editor's own showToast / showActionNotice (a juce::String, not the engine's 128-byte buffer):
        // PluginEditorNavigation.cpp and PluginEditorShortcutDispatch.cpp, added in v22 (B-11574).
        if (juce::String (notices.entries[index].english).startsWith ("This view uses mono or stereo.")) continue;
        auto text = juce::String::fromUTF8 (notices.entries[index].japanese);
        text = text.replace ("%1", "POST").replace ("%2", "POST").replace ("%3", "POST");
        if (text.getNumBytesAsUTF8() >= 128)
        {
            std::cerr << "Japanese toast exceeds its UTF-8 buffer: " << text << '\n';
            valid = false;
        }
    }
    // The accepted version components and comparison levels also fit at their boundaries.
    for (const auto* english : {
        "Hypha v2147483647.2147483647.2147483647 available; open PRE / POST for downloads",
        u8"TP limit: PRE \u221224.0 dB, need +24.0 dB",
        "PRE / POST LISTEN is using POST. End it or press RETURN, then press the role again.",
        "C could not switch at this playhead. A remains live; retry when C is ready.",
        "Some Kirin OS sets were not read. Update Kirin OS and Hypha." })
    {
        const auto text = i18n::translate (english, i18n::Language::japanese);
        if (! i18n::hasTranslation (english) || text.getNumBytesAsUTF8() >= 128)
        {
            std::cerr << "Japanese notice boundary: " << text << '\n';
            valid = false;
        }
    }
    if (! valid) std::exit (EXIT_FAILURE);
}
}
