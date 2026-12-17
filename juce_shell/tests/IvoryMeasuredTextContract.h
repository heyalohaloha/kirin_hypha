#pragma once

#include "../src/HyphaIvoryAltFace.h"
#include "../src/HyphaLanguage.h"

namespace hypha::tests::ivory_vu_contract
{
template<class Area, class Require>
void compareMeasuredSongPaint (Area box, const juce::String& song, const juce::Font& chosen, Require require)
{
    juce::Image oldPath (juce::Image::ARGB, 240, 45, true);
    juce::Image candidate (juce::Image::ARGB, 240, 45, true);
    {
        juce::Graphics g (oldPath);
        g.setColour (juce::Colours::white);
        g.setFont (minimumLabelFont (chosen, chosen.getHeight()));
        g.drawText (song, box, juce::Justification::centredLeft, false);
    }
    text_style::ShownTextLog log;
    {
        juce::Graphics g (candidate);
        g.setColour (juce::Colours::white);
        text_style::drawMeasured (g, song, box, chosen, juce::Justification::centredLeft);
        require (g.getCurrentFont() == chosen, "the chosen face, style and height remain selected");
    }
    require (log.texts().size() == 1 && log.texts()[0] == song && log.areas()[0] == box.toFloat(),
             "the exact prepared song and box are recorded without a second translation");
    int ink = 0;
    for (int y = 0; y < candidate.getHeight(); ++y)
        for (int x = 0; x < candidate.getWidth(); ++x)
        {
            const auto after = candidate.getPixelAt (x, y);
            require (oldPath.getPixelAt (x, y) == after, "measured song ink matches the direct draw");
            ink += after.getAlpha() != 0;
        }
    require (ink > 0, "parity must include actual song ink");
}

template<class Require>
void verifyMeasuredSongPaint (Require require)
{
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    const auto base = labelFont (presentation::forEditor (450, 300), typography::TextRole::legend,
                                 typography::Composition::instrument);
    const auto ascii = juce::String ("PREPARING"); // A synthetic title that would otherwise translate.
    const auto song = juce::String::fromUTF8 (u8"テスト曲 · v3");
    const auto latin = hybrid_vu::ivory_alt::songNameFont (base, ascii);
    const auto native = hybrid_vu::ivory_alt::songNameFont (base, song);
    require (latin == base && native.getHeight() == base.getHeight(), "song selection preserves the ASCII face and chosen height");
    compareMeasuredSongPaint (juce::Rectangle<int> (5, 7, 205, 30), song, native, require);
    compareMeasuredSongPaint (juce::Rectangle<float> (5.4f, 7.6f, 205.0f, 30.0f), song, native, require);
    compareMeasuredSongPaint (juce::Rectangle<float> (5.4f, 7.6f, 205.0f, 30.0f), ascii, latin, require);
}
}
