#pragma once

#include <juce_graphics/juce_graphics.h>

#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <cmath>

// SPACE の BAL と CORR の下に引く横の細い目盛。数字は呼ぶ側が大きく出し、ここは位置だけを見せる。
namespace hypha::space_scales
{
inline constexpr float balanceRangeDb = 6.0f;

// position は 0（左端）〜1（右端）。known でない時は印を出さない（線と中央の目盛だけ）。
inline void paint (juce::Graphics& g, juce::Rectangle<float> area, float position, bool known,
                   const char* leftEnd, const char* rightEnd, const juce::Font& font)
{
    const bool ends = area.getWidth() >= 90.0f && area.getHeight() >= 16.0f;
    if (ends)
    {
        auto words = area.removeFromBottom (font.getHeight());
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (font, font.getHeight()));
        text_style::drawText (g, juce::String::fromUTF8 (leftEnd), words.toNearestInt(), juce::Justification::centredLeft);
        text_style::drawText (g, juce::String::fromUTF8 (rightEnd), words.toNearestInt(), juce::Justification::centredRight);
    }
    const auto track = area.reduced (4.0f, 0.0f);
    const float y = track.getCentreY();
    g.setColour (COL_MUTED.withAlpha (0.55f));
    g.drawLine (track.getX(), y, track.getRight(), y, 1.0f);
    for (const float at : { 0.0f, 0.5f, 1.0f })
    {
        const float x = track.getX() + track.getWidth() * at;
        g.drawLine (x, y - (at == 0.5f ? 4.0f : 2.5f), x, y + (at == 0.5f ? 4.0f : 2.5f), 1.0f);
    }
    if (! known) return;
    const float centre = track.getCentreX();
    const float x = track.getX() + track.getWidth() * juce::jlimit (0.0f, 1.0f, position);
    g.setColour (COL_SPECTRUM_POST.withAlpha (0.55f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x, centre), y - 1.5f,
                                                            juce::jmax (x, centre), y + 1.5f));
    g.setColour (COL_FLORA_BR);
    g.fillRoundedRectangle ({ x - 2.0f, y - 6.0f, 4.0f, 12.0f }, 2.0f);
}
}
