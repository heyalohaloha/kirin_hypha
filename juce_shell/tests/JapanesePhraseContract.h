#pragma once

#include "../src/HyphaTextStyle.h"
#include "../src/HyphaLanguage.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
inline void verifyJapanesePhrases()
{
    const auto font = nativeTextFontLike (labelFont (presentation::forEditor (300, 200),
                                                    typography::TextRole::body));
    const char* const phrases[][4] {
        { u8"PREとPOSTのタイミングを確認できません。", u8"PREと", u8"タイミングを", u8"確認できません。" },
        { u8"音源の登録情報がファイルと合いません。", u8"音源の", u8"登録情報が", u8"ファイルと" },
        { u8"Kirin OSで Reference のセットを選択してください。", "Kirin OS", u8"Reference のセット", u8"選択してください。" },
        { u8"CHECK セットと Reference の範囲を表示します。", u8"CHECK セット", u8"Reference の範囲", u8"表示します。" },
        { u8"SOURCE 1とSOURCE 2を聴いてから答えを表示してください。", "SOURCE 1", "SOURCE 2", u8"表示してください。" },
        { u8"音源を確認しました。そのまま比較できます。", u8"確認しました。", u8"そのまま", u8"比較できます。" },
        { u8"PREを再選択します。音源を読み込み、設定を切り替えます。", u8"再選択します。", u8"読み込み、", u8"切り替えます。" },
        { u8"同じボタンを押し直すと、取り込みを取り消せます。", u8"押し直すと、", u8"取り込みを", u8"取り消せます。" },
        { u8"Sample PeakとPeak Holdを同じ区間で表示します。", "Sample Peak", "Peak Hold", u8"表示します。" },
        { u8"Momentary LoudnessとShort-term Loudnessを比較します。", "Momentary Loudness", "Short-term Loudness", u8"比較します。" },
    };
    const auto verify = [&font] (const juce::String& text, const char* first,
                                const char* second, const char* third)
    {
        const juce::String kept[] { juce::String::fromUTF8 (first), juce::String::fromUTF8 (second),
                                    juce::String::fromUTF8 (third) };
        auto minimum = 0.0f;
        for (const auto& phrase : kept)
        {
            if (! text.contains (phrase))
            {
                std::cerr << "Japanese phrase missing from its sentence: " << phrase << " / " << text << '\n';
                std::exit (EXIT_FAILURE);
            }
            minimum = std::max (minimum, font.getStringWidthFloat (phrase));
        }
        for (auto width = minimum + 15.0f; width < font.getStringWidthFloat (text); width += 5.0f)
        {
            const auto lines = text_style::japaneseLines (text, font, width);
            const auto joined = lines.joinIntoString ("\n");
            for (const auto& phrase : kept)
                if (! joined.contains (phrase))
                {
                    std::cerr << "Japanese phrase split at " << width << ": " << joined << '\n';
                    std::exit (EXIT_FAILURE);
                }
            if (joined.removeCharacters (" \n") != text.removeCharacters (" "))
            {
                std::cerr << "Japanese line breaking changed the text at " << width << ": " << joined << " / " << text << '\n';
                std::exit (EXIT_FAILURE);
            }
            for (const auto& line : lines)
                if (font.getStringWidthFloat (line) > width + 0.5f)
                {
                    std::cerr << "Japanese line too wide at " << width << ": " << line << '\n';
                    std::exit (EXIT_FAILURE);
                }
        }
    };
    for (const auto& row : phrases)
        verify (juce::String::fromUTF8 (row[0]), row[1], row[2], row[3]);
    // Also check the text that the VERSION BLIND reveal action really translates in production.
    // Keep the legacy source-label/period case above as an independent regression.
    verify (i18n::translate ("Listen to SOURCE 1 and SOURCE 2, then reveal", i18n::Language::japanese),
            "SOURCE 1", u8"2を", u8"表示します");
    verify (i18n::translate ("PRE is no longer available. Open the PRE list again.", i18n::Language::japanese),
            u8"そのPREは", u8"現在使用できません。", u8"一覧を開き直します。");
}
}
