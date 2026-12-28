#pragma once

#include "../src/HyphaMaximumPeakDisplay.h"
#include "../src/HyphaObservatoryView.h"

namespace hypha::tests
{
template <typename Require>
void verifyMaximumPeakLabel (const observatory::View& view, juce::Rectangle<int> cell,
                             const text_style::ShownTextLog& log, Require require)
{
    namespace peak = observatory::maximum_peak_display;
    const auto size = presentation::forEditor (view.getWidth(), view.getHeight());
    const auto compact = view.experienceFamily() == observatory::ExperienceFamily::compactMeter;
    const auto numberFont = monoFont (size, compact ? typography::TextRole::primaryValue
                                                  : typography::TextRole::secondaryValue,
                                      typography::Composition::facts);
    const auto locate = [&] (const juce::String& text) -> juce::Rectangle<float> {
        for (int i = 0; i < log.texts().size(); ++i)
            if (log.texts()[i] == text && cell.toFloat().contains (log.areas()[(size_t) i].getCentre()))
                return log.areas()[(size_t) i];
        return {};
    };
    const auto label = locate ("MAX TP");
    const auto plain = locate ("dBTP");
    const auto full = locate (peak::lowerBoundUnit());
    const auto sign = locate (peak::sign());
    require (! label.isEmpty(), "pending MAX TP keeps its metric label");
    require (full.isEmpty() == ! sign.isEmpty(), "pending MAX TP uses exactly one lower-bound marker");
    if (! full.isEmpty())
    {
        require (! label.intersects (full), "the qualified unit does not overlap the metric label");
        const auto unitFont = labelFont (size, typography::TextRole::unit, typography::Composition::facts);
        require (text_style::shownWidth (unitFont, peak::lowerBoundUnit(), text_style::LabelPolicy::fixed)
                    <= full.getWidth(), "qualified dBTP is drawn in full, not ellipsized");
    }
    else
    {
        require ((compact || view.getWidth() < 900) && ! plain.isEmpty() && ! sign.intersects (label) && ! sign.intersects (plain),
                 u8"only a narrow MAX TP cell moves ≥ to the number and keeps the dBTP unit");
        const auto glyphFont = symbolFontLike (numberFont, peak::boundCodepoint);
        require (glyphFont.getHeight() == numberFont.getHeight()
                    && glyphFont.getStyleFlags() == numberFont.getStyleFlags()
                    && sameFaceHasGlyph (glyphFont, peak::boundCodepoint),
                 u8"the rendered ≥ comes from its own mono or equal-weight Latin glyph, not fallback shaping");
        const auto render = [&] (const juce::String& value) {
            auto image = juce::Image (juce::Image::ARGB, 80, 48, true);
            juce::Graphics g (image);
            const auto scale = 32.0f / glyphFont.getHeight();
            g.addTransform (juce::AffineTransform::scale (scale));
            g.setFont (symbolFontLike (numberFont, peak::boundCodepoint));
            g.setColour (COL_NORMAL);
            text_style::drawText (g, value, juce::Rectangle<float> (80.0f / scale, 48.0f / scale),
                                  juce::Justification::centred, false);
            return image;
        };
        const auto mark = render (peak::sign()), slash = render ("/"), greater = render (">");
        bool visible = false, distinctSlash = false, distinctGreater = false;
        for (int y = 0; y < mark.getHeight(); ++y)
            for (int x = 0; x < mark.getWidth(); ++x)
            {
                const auto pixel = mark.getPixelAt (x, y);
                visible |= ! pixel.isTransparent();
                distinctSlash |= pixel != slash.getPixelAt (x, y);
                distinctGreater |= pixel != greater.getPixelAt (x, y);
            }
        require (visible && distinctSlash && distinctGreater,
                 "actual qualified mark has visible ink and is neither the slash nor the greater-only glyph");
    }
}

template <typename Require>
void verifyForcedPeakMarker (Require require)
{
    namespace peak = observatory::maximum_peak_display;
    const auto size = presentation::forEditor (300, 200);
    const auto unitFont = labelFont (size, typography::TextRole::unit, typography::Composition::facts);
    const auto font = monoFont (size, typography::TextRole::primaryValue, typography::Composition::facts);
    const auto lower = juce::String::fromUTF8 (u8"−11.1");
    const auto representation = peak::appearance ("dBTP", lower, unitFont, 0.0f);
    require (representation.prefix && representation.unit == "dBTP", "non-fitting bound falls back without losing dBTP");
    auto image = juce::Image (juce::Image::ARGB, 200, 64, true);
    juce::Graphics g (image);
    g.setColour (COL_NORMAL);
    text_style::ShownTextLog log;
    peak::paintNumber (g, font, {}, lower, true, image.getBounds().toFloat(), juce::Justification::centred);
    const auto glyphFont = symbolFontLike (font, peak::boundCodepoint);
    require (log.texts().contains (peak::sign()) && sameFaceHasGlyph (glyphFont, peak::boundCodepoint),
             "the forced narrow fallback really draws the lower-bound glyph, with known character support");
    const auto wide = juce::String::fromUTF8 (u8"−100.0");
    const auto first = log.areas().front().getX();
    text_style::ShownTextLog next;
    peak::paintNumber (g, font, {}, wide, true, image.getBounds().toFloat(), juce::Justification::centred);
    require (next.texts().contains (peak::sign())
             && std::abs (first - next.areas().front().getX() - tabularTextWidth (font, "0")) < 0.01f,
             "an extra digit shifts the lower-bound marker by one digit and keeps the decimal point fixed");
}
}
