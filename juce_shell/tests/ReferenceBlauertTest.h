#pragma once

// 2026-10-04：B・C・V のスペクトルの図の右上の
// 「1k vs 300-400·3-4k / A 1.2 dB LOWER」。300-400 Hz・3-4 kHz に対する 1 kHz の高さを A を主語に言う（同じ日に
// 「A を主語に言葉で」）。日本語では「300-400·3-4kに対する1k / Aが1.2 dB低い」。差が出せなければ何も出さず、
// 3–4 kHz まで描かない図（LOW FREQUENCY）には帯も出さない。
#include "ReferenceCheckPageTest.h"
#include "../src/HyphaReferenceBlauertZones.h"

namespace hypha::tests
{
inline void verifyReferenceBlauertReadout()
{
    using namespace reference_guide_contract;
    using reference_ui::blauertReadout;
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    require (blauertReadout ('C', { 0.0, 1.24 }) == juce::String::fromUTF8 (u8"1k vs 300-400·3-4k / A 1.2 dB LOWER")
                 && blauertReadout ('B', { 2.36, 0.0 }) == juce::String::fromUTF8 (u8"1k vs 300-400·3-4k / A 2.4 dB HIGHER")
                 && blauertReadout ('V', { 0.04, 0.0 }) == juce::String::fromUTF8 (u8"1k vs 300-400·3-4k / A SAME AS V")
                 && blauertReadout ('C', { nan, 0.0 }).isEmpty() && blauertReadout ('C', {}).isEmpty(),
             "the Blauert readout says how A's 1 kHz sits against the compared side, and nothing when it cannot be read");
    require (i18n::translate (blauertReadout ('C', { 0.0, 1.24 }), i18n::Language::japanese)
                 == juce::String::fromUTF8 (u8"300-400·3-4kに対する1k ／ Aが1.2 dB低い"),
             "the Blauert readout reads in Japanese");
    const auto full = juce::String::fromUTF8 (u8"1 kHz vs 300–400 Hz·3–4 kHz / A 1.2 dB LOWER");
    require (blauertReadout ('C', { 0.0, 1.24 }, true) == full
                 && i18n::translate (full, i18n::Language::japanese)
                    == juce::String::fromUTF8 (u8"300–400 Hz・3–4 kHzに対する1 kHz ／ Aが1.2 dB低い"),
             "the full caption names every frequency unit in both languages");
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
        for (const int width : { 300, 600, 900 })
        {
            const i18n::ScopedLanguage scoped (language);
            auto context = presentation::forEditor (width, width * 2 / 3);
            context.referenceCompact = width == 300;
            juce::Image image (juce::Image::ARGB, width, 100, true);
            juce::Graphics g (image);
            text_style::ShownTextLog shown;
            reference_ui::paintBlauertReadout (g, { 4.0f, 20.0f, static_cast<float> (width - 8), 75.0f },
                                              'C', { 0.0, 1.24 }, 20.0, 20'000.0, context);
            const auto expected = i18n::translate (width == 300 ? blauertReadout ('C', { 0.0, 1.24 }) : full, language);
            require (shown.texts().contains (expected), "the available C plot width draws its complete caption, with units in the wider layouts");
        }
    require (reference_ui::blauertShown (20.0, 20'000.0) && ! reference_ui::blauertShown (20.0, 300.0)
                 && ! reference_ui::blauertShown (20.0, 250.0),
             "the bands are not drawn on a chart that stops below 3-4 kHz");
    // C の画面の値（ReferenceCheckPageTest の窓）：A と C は 64 帯域の傾きだけが違う。Blauert の差は傾きの差から
    // 決まる（1 kHz の 2 帯域の平均の位置 35.5 と、300-400 Hz・3-4 kHz の平均の位置 36.5 の差 1 帯域ぶん）。
    const auto a = kirinWindow (0.0f, { -20.0, -14.0, -18.0, -30.0 }, 300);
    const auto c = kirinWindow (-6.0f, { -16.5, -11.5, -15.0, -28.5 }, 300);
    const auto contrasts = reference_ui::blauertVersus (a->centersHz, a->medianDb, c->centersHz, c->medianDb);
    require (std::abs (contrasts.aMinusOther() + 6.0 / 63.0) < 1.0e-4 && blauertReadout ('C', contrasts).endsWith ("A 0.1 dB LOWER"),
             "the C page reads the difference between its two windows");
    auto shifted = *c;
    shifted.centersHz[40] *= 1.01;
    require (std::isnan (reference_ui::blauertVersus (a->centersHz, a->medianDb, shifted.centersHz, shifted.medianDb).aMinusOther()),
             "windows measured on different bands are not compared");
}
}
