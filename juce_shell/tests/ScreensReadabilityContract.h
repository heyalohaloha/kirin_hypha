#pragma once

#include <iostream>
#include "../src/HyphaAttackComponent.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaLevelConditionFit.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaTheme.h"
#include "../src/HyphaTruePeakRail.h"
#include "../src/HyphaVuNeedlePainter.h"

// 1.1.60 の画面の点検で直した所を戻さないための試験。
namespace hypha::tests::screens_readability
{
inline bool verify()
{
    bool ok = true;   // 落ちる所は全部言う。
    const auto fail = [&ok] (const juce::String& why)
    {
        std::cerr << "screens readability: " << why << '\n';
        ok = false;
    };
   #if JUCE_MAC
    // 日本語が最も細い太さで描かれない。
    const auto native = nativeTextFontLike (labelFont (labelFont (presentation::defaultContext(),
        typography::TextRole::body), 14.0f));
    if (native.getTypefaceName() == "Hiragino Sans" && native.getTypefaceStyle() != "W3")
        fail ("Japanese text uses a hairline weight: " + native.getTypefaceStyle());
   #endif
    // BLIND の結果の行が、別の型（Matched %1 dB）に取られて英語混じりにならない。
    const auto matched = i18n::translate ("Matched level: PRE -0.9 dB; POST 0.0 dB", i18n::Language::japanese);
    if (matched.contains ("level"))
        fail ("BLIND matched level is half translated: " + matched);
    // 小さい VU：レールの下の +3 は目盛りの端から中央寄りへ逃がす（右の -10 に重ねない）。
    {
        const auto context = presentation::forEditor (300, 200);
        const auto face = hybrid_vu::needle_painter::faceBounds ({ 0, 0, 300, 200 });
        for (int channel = 0; channel < 2; ++channel)
            for (const auto& label : hybrid_vu::peak_rail::labels (face, channel, context))
                if (label.text == "+3")
                {
                    const auto end = hybrid_vu::peak_rail::point (face, channel, hybrid_vu::truePeakNormalized (3.0));
                    const auto shift = (label.area.getCentreX() - end.x) * (channel == 0 ? 1.0f : -1.0f);
                    if (shift < label.area.getWidth() * 0.5f)
                        fail ("small VU +3 sits on the dial scale");
                }
    }
    // Real buttons, not the catalog alone: hover text is provided in both languages.
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage locale (language);
        observatory::View view (observatory::Role::post);
        const auto context = presentation::forEditor (300, 200);
        const auto font = labelFont (context, typography::TextRole::status, typography::Composition::facts);
        for (const auto& condition : { std::pair { uint8_t (KIRIN_COMPARISON_REASON_NO_PAIR), "Select PRE" },
                                      std::pair { uint8_t (KIRIN_COMPARISON_REASON_PRE_BYPASSED), "Enable PRE" },
                                      std::pair { uint8_t (KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH), "Match bus layout" } })
        {
            const auto width = int (std::ceil (text_style::shownWidth (font, condition.second)));
            const auto shown = comparison_presentation::fittingLevelCondition (font, width,
                KIRIN_COMPARISON_STATE_REJECTED, condition.first, false, false);
            if (shown != condition.second || text_style::shownWidth (font, shown) > width)
                fail (juce::String ("LEVEL condition does not fit native font: ") + condition.second);
        }
        for (const auto& pair : { std::pair { "observatory-level", "Show loudness and peaks" },
                                 std::pair { "observatory-time", "Show changes over time" },
                                 std::pair { "observatory-frequency", "Show frequencies" },
                                 std::pair { "observatory-space", "Show stereo balance and width" },
                                 std::pair { "observatory-domain-cycle", "Choose a meter page" },
                                 std::pair { "history-previous-tp", u8"Hold the previous true-peak event above −" "1 dBTP; measurement continues" },
                                 std::pair { "history-next-tp", u8"Hold the next true-peak event above −" "1 dBTP; measurement continues" },
                                 std::pair { "history-live", "Resume scrolling history; measurement and maximum values stay unchanged" },
                                 std::pair { "history-copy", "Copy the end time of the measured interval (host clock, not always project time)" } })
        {
            auto* button = dynamic_cast<juce::Button*> (view.findChildWithID (pair.first));
            const auto english = juce::String::fromUTF8 (pair.second);
            if (! i18n::hasTranslation (english) || ! button || button->getTooltip() != i18n::tr (english))
                fail (juce::String ("missing translated hover action: ") + pair.first);
        }
    }
    return ok;
}
}
