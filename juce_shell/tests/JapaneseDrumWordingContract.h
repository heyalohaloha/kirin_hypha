#pragma once

#include "../src/HyphaAttackV2Model.h"
#include "../src/HyphaLanguage.h"
#include <iostream>

namespace hypha::tests
{
inline bool verifyJapaneseDrumWording()
{
    using namespace attack_v2;
    struct Reason { std::uint8_t code; const char* english; const char* japanese; };
    const Reason reasons[] {
        { KIRIN_REASON_SILENT, "Silent", u8"帯域に音なし" },
        { KIRIN_REASON_BOTH_SILENT, "Both silent", u8"両側に音なし" },
        { KIRIN_REASON_RINGING, "Ringing", u8"余韻あり" },
        { KIRIN_REASON_NEXT_HIT, "Next hit", u8"次の打音" },
        { KIRIN_REASON_WAITING_PUBLICATION, "Waiting for publication", u8"結果の反映待ち" },
        { KIRIN_REASON_SEMANTICS, "Update PRE", u8"PREを更新" },
        { KIRIN_REASON_LONG_TAIL, "Long tail", u8"余韻が長い" },
    };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (language);
        const bool ja = language == i18n::Language::japanese;
        if (i18n::tr ("Previous readings shown. Facts below are for the current pass.") != juce::String::fromUTF8 (
                ja ? u8"表示中の値は前回のものです。下の情報は今回の再生区間です。" : "Previous readings shown. Facts below are for the current pass.")) return false;
        if (evidenceClassCounts ({ 2, 0, 1, 3, 0 }) != juce::String::fromUTF8 (
                ja ? u8"確定 2打・不明 1打・測定中 3打" : "Measured 2, Unknown 1, Measuring 3")
            || evidenceClassCounts ({ 0, 0, 0, 0, 0 }).isNotEmpty()
            || finishText (KIRIN_FINISH_ACQUIRING) != juce::String::fromUTF8 (ja ? u8"測定中" : "Acquiring")
            || finishText (KIRIN_FINISH_NOT_KEPT) != juce::String::fromUTF8 (ja ? u8"音を保持していません" : "Not retained"))
        {
            std::cerr << "DRUM evidence wording: counts or finish\n";
            return false;
        }
        for (const auto& reason : reasons)
            if (reasonText (reason.code, true) != juce::String::fromUTF8 (
                    language == i18n::Language::japanese ? reason.japanese : reason.english))
            {
                std::cerr << "DRUM reason wording: " << reason.english << '\n';
                return false;
            }
    }
    const i18n::ScopedLanguage scoped (i18n::Language::japanese);
    Lane lane;
    lane.unbounded = true;
    if (laneReason (lane) != juce::String::fromUTF8 (u8"範囲なし")) return false;
    lane.unbounded = false; lane.number.valid = true; lane.scope = Scope::wholeInterval;
    lane.withinResolution = true;
    return laneReason (lane) == juce::String::fromUTF8 (u8"測定できる細かさの範囲内");
}
}
