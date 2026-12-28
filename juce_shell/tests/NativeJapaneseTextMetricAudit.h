#pragma once

#include <array>
#include <cmath>
#include <iostream>
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaLanguage.h"

namespace hypha::tests::native_japanese_metrics
{
inline auto tsv (juce::String text)
{
    return text.replace ("\t", " ").replace ("\r", "").replace ("\n", " / ").toStdString();
}

inline bool print (juce::Component& page, const juce::String& stem)
{
    if (! stem.contains ("-ja-900-1x")
        || juce::SystemStats::getEnvironmentVariable ("KIRIN_NATIVE_JA_METRICS", {}) != "1")
        return true;

    static bool header = false;
    if (! header)
    {
        std::cout << "NATIVE_JA_HEADER\tsurface\traster_scale\tlogical_w\tlogical_h\traster_w\traster_h"
                     "\trequested_family\trequested_style\tresolved_family\tresolved_style\tfont_h\tascent\tdescent\tkerning\tbox_w\tclip_w\tclip_h"
                     "\trequired_w\tsent_w\trequired_spare\tsent_spare\tvertical_spare\trequested\tsent_to_paint\n";
        header = true;
    }
    for (const auto scale : { 1.0f, 1.25f, 1.5f, 1.75f })
    {
        text_style::ShownTextLog log;
        log.enableNativeMetrics();
        const auto bounds = page.getLocalBounds();
        const auto snapshot = page.createComponentSnapshot (bounds, true, scale);
        if (! snapshot.isValid()) return false;
        for (const auto& row : log.nativeMetrics())
        {
            const auto room = row.area.getIntersection (row.clip);
            if (! std::isfinite (row.required) || ! std::isfinite (row.sentWidth)) return false;
            std::cout << "NATIVE_JA\t" << tsv (stem) << '\t' << scale << '\t'
                      << bounds.getWidth() << '\t' << bounds.getHeight() << '\t'
                      << snapshot.getWidth() << '\t' << snapshot.getHeight() << '\t'
                      << tsv (row.family) << '\t' << tsv (row.style) << '\t'
                      << tsv (row.resolvedFamily) << '\t' << tsv (row.resolvedStyle) << '\t'
                      << row.height << '\t' << row.ascent << '\t' << row.descent << '\t' << row.kerning << '\t'
                      << row.area.getWidth() << '\t' << room.getWidth() << '\t' << room.getHeight() << '\t'
                      << row.required << '\t' << row.sentWidth << '\t'
                      << room.getWidth() - row.required << '\t' << room.getWidth() - row.sentWidth << '\t'
                      << room.getHeight() - row.height << '\t' << tsv (row.requested) << '\t'
                      << tsv (row.sentToPaint) << '\n';
        }
        if (log.nativeMetrics().empty())
            std::cout << "NATIVE_JA_NO_ROW\t" << tsv (stem) << '\t' << scale << '\n';
    }
    return true;
}

// Smoke/negative controls use normal local strings and an offscreen image, no device or popup.
inline bool textReceiptContract()
{
    juce::Image image (juce::Image::ARGB, 900, 600, true);
    juce::Graphics g (image);
    const i18n::ScopedLanguage lang (i18n::Language::japanese);
    const auto label = juce::String::fromUTF8 ("停止中の処理サイズは未確認");
    text_style::ShownTextLog log;
    text_style::drawText (g, label, juce::Rectangle<int> (0,0,800,40), juce::Justification::centredLeft, false);
    if (! log.nativeMetrics().empty()) return false;
    log.clear(); log.enableNativeMetrics();
    text_style::drawText (g, label, juce::Rectangle<int> (0,0,800,40), juce::Justification::centredLeft, false);
    text_style::drawText (g, label, juce::Rectangle<int> (0,40,2,40), juce::Justification::centredLeft, false);
    text_style::drawEllipsized (g, label, {0,80,32,40}, juce::Justification::centredLeft);
    if (log.nativeMetrics().size() != 3u) return false;
    const auto& m = log.nativeMetrics();
    return m[0].requested == label && m[0].sentToPaint == label && m[0].required <= 800.f
        && m[1].requested == label && m[1].required > 2.f
        && m[2].requested == label && m[2].sentToPaint != label
        && m[2].required > m[2].sentWidth && m[2].sentWidth <= 32.f;
}
}
