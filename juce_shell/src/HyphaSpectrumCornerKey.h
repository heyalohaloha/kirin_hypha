#pragma once

#include "HyphaLanguage.h"
#include "HyphaObservatoryContract.h"
#include "HyphaPresentationContext.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

// FREQ の図の角の小さな名。縦の単位は 1 か所、線の名は線と同じ色と太さで添える。
namespace hypha::spectrum_corner_key
{
// 角の字の下地。線・塗りが字の上を通らないようにする。200% より小さい窓では図が低く、
// 下地が今の線を長く隠すので敷かない（線を先に見せる）。
inline void backing (juce::Graphics& g, juce::Rectangle<float> area, const presentation::Context& presentation)
{
    if (! observatory::isFullDensity (presentation.density)) return;
    g.setColour (BG.withAlpha (0.92f));
    g.fillRect (area);
}

inline void paint (juce::Graphics& g, juce::Rectangle<float> plot, bool delta, bool peakShown,
                   presentation::Context presentation, bool unitOnly = false, bool mark = false)
{
    const auto font = monoFont (presentation, typography::TextRole::legend, typography::Composition::visualization);
    g.setFont (labelFont (font, font.getHeight()));
    const float height = font.getHeight() + 4.0f;
    auto x = plot.getX() + 7.0f;
    const auto y = plot.getY() + 4.0f;
    const auto word = [&] (const juce::String& text, juce::Colour colour) {
        const auto width = text_style::shownWidth (font, text) + 4.0f;
        backing (g, { x, y, width + 10.0f, height }, presentation);
        g.setColour (colour);
        text_style::drawText (g, text, juce::Rectangle<float> (x, y, width, height).toNearestInt(),
                              juce::Justification::centredLeft, false);
        x += width + 10.0f; };
    const auto line = [&] (juce::Colour colour, float thickness) {
        backing (g, { x, y, 18.0f, height }, presentation);
        g.setColour (colour);
        g.fillRoundedRectangle (x, y + height * 0.5f - thickness * 0.5f, 14.0f, thickness, thickness * 0.5f);
        x += 18.0f; };
    backing (g, { x - 4.0f, y, 4.0f, height }, presentation);
    word (delta ? "dB" : "dBFS", COL_TEXT_TERTIARY);
    if (unitOnly) return; // 止まっている・比べられない時も、縦の目盛の単位は残す。
    if (delta)
    {
        line (COL_SPECTRUM_DELTA, 2.5f);
        word (juce::String::charToString (0x0394), COL_SPECTRUM_DELTA);
        line (COL_SPECTRUM_PRE, 1.25f);
        word ("PRE", COL_SPECTRUM_PRE);
        line (COL_SPECTRUM_POST.withAlpha (0.6f), 1.25f);
        word ("POST", COL_SPECTRUM_POST);
        if (! mark) return;
        // 固定した差が今の差と重なっていても、何を固定したかをここで読める。
        line (COL_FLORA_BR, 1.5f);
        word ("MARK", COL_FLORA_BR);
        return;
    }
    line (COL_SPECTRUM_POST, 2.5f);
    word (i18n::tr ("Now"), COL_TEXT_SECONDARY);
    if (peakShown)
    {
        line (COL_FLORA_BR.withAlpha (0.7f), 1.0f);
        word (i18n::tr ("Max"), COL_TEXT_SECONDARY);
    }
}
}
