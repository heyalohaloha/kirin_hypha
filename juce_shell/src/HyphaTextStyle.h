#pragma once

#include "HyphaTheme.h"

#include <vector>

// Every piece of Hypha's screen text is drawn through these calls (INV-S40). They show the text
// in the current language (HyphaLanguage.h), except controls explicitly given a fixed label.
// Japanese text uses the native text font at the height the caller chose. English and fixed
// labels are drawn exactly as the caller asked.
namespace hypha::text_style
{
// Fixed control labels keep their literal spelling; explanatory text remains localized.
enum class LabelPolicy { localized, fixed, fixedNativeBold };

// The text the calls below show for `text`, and the width it takes when drawn in `font`.
juce::String shownText (const juce::String&, LabelPolicy = LabelPolicy::localized);
float shownWidth (const juce::Font&, const juce::String&, LabelPolicy = LabelPolicy::localized);

int requiredWidth (const juce::Font&, const juce::String&,
                   const typography::TextStyle&, int minimum = 0);
int requiredLineHeight (const typography::TextStyle&, int minimum = 0) noexcept;
juce::String ellipsizedText (const juce::String&, const juce::Font&, float width);
// A long song title is cut before its version (" · v5"), which stays, so versions of one song stay
// apart (2026-10-18). A title without a version is cut at its end, as ellipsizedText cuts it.
juce::String ellipsizedKeepingVersion (const juce::String&, const juce::Font&, float width);
void draw (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
           const presentation::Context&, typography::TextRole,
           juce::Justification, int maximumLines = 1,
           typography::Composition = typography::Composition::shell,
           LabelPolicy = LabelPolicy::localized);
void drawEllipsized (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                     juce::Justification);
void drawEllipsizedKeepingVersion (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                                   juce::Justification, LabelPolicy = LabelPolicy::localized);
// The lines Japanese `shown` breaks into at `width` in `font`: a line never starts with closing
// punctuation or a small kana, never ends with an opening bracket, and keeps phrases and fixed terms whole.
juce::StringArray japaneseLines (const juce::String& shown, const juce::Font&, float width);
// The height of `shown` (text already in the current language) wrapped to `width` in `font`, as
// drawLines and the wrapping roles draw it: Japanese breaks between phrases and keeps a fifth of a line
// between lines, since it has no spaces or descenders to separate them.
float wrappedHeight (const juce::String& shown, const juce::Font&, int width);
// The height drawLines gives `text` at `width`: in the current language, and in the native font
// when that is Japanese.
float shownWrappedHeight (const juce::String& text, const juce::Font&, int width, LabelPolicy = LabelPolicy::localized);
int shownWrappedLineCount (const juce::String& text, const juce::Font&, int width, LabelPolicy = LabelPolicy::localized);
// Up to `maximumLines` lines, wrapped at spaces (or anywhere in Japanese) and never compressed.
void drawLines (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                juce::Justification, int maximumLines, LabelPolicy = LabelPolicy::localized);
void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
               juce::Justification, bool useEllipsesIfTooLong = true);
void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<float>,
               juce::Justification, bool useEllipsesIfTooLong = true);
// A pre-localized image line (including a user-entered name) must not be translated again.
void drawText (juce::Graphics&, const juce::String&, juce::Rectangle<float>,
               juce::Justification, bool useEllipsesIfTooLong, LabelPolicy);
void drawText (juce::Graphics&, const juce::String&, int x, int y, int width, int height,
               juce::Justification, bool useEllipsesIfTooLong = true);

// A user name already fitted in a chosen font. Keep the same face and exact rectangle,
// including the original integer or fractional placement; do not translate or refit it.
void drawMeasured (juce::Graphics&, const juce::String&, juce::Rectangle<int>,
                   const juce::Font&, juce::Justification);
void drawMeasured (juce::Graphics&, const juce::String&, juce::Rectangle<float>,
                   const juce::Font&, juce::Justification);

// Record one actual tabular paint after its glyphs are drawn, without painting
// or translating a second string. Use the drawn run bounds, not a model value.
void noteOverwideTabularText (const juce::String&); // test log only
void observePaintedTabularText (juce::Graphics&, const juce::String&, juce::Rectangle<float> ink);

// What the screen said, for tests: while a log lives on this thread, every call above that draws
// appends the text it drew (in the current language, after any ellipsis), in drawing order, and the
// area it was drawn in (in the coordinates of that call; empty when a caller adds text itself).
class ShownTextLog final
{
public:
    ShownTextLog() noexcept;
    ~ShownTextLog();
    struct NativeTextMetric
    {
        juce::String requested, sentToPaint, family, style, resolvedFamily, resolvedStyle;
        juce::Rectangle<float> area, clip;
        float required {}, sentWidth {}, height {}, ascent {}, descent {}, kerning {};
    };
    const auto& nativeMetrics() const noexcept { return measured; }
    void enableNativeMetrics() noexcept { captureNative = true; }
    void captureNativeMetric (juce::Graphics& g, const juce::String& painted,
                              juce::Rectangle<float> area, const juce::String& requested)
    {
        if (! captureNative) return;
        const auto& source = requested.isEmpty() ? painted : requested;
        if (! requiresJapaneseGlyphs (source)) return;
        const auto font = g.getCurrentFont();
        const auto face = font.getTypefacePtr();
        measured.push_back ({ source, painted, font.getTypefaceName(), font.getTypefaceStyle(),
                              face != nullptr ? face->getName() : juce::String {},
                              face != nullptr ? face->getStyle() : juce::String {},
                              area, g.getClipBounds().toFloat(),
                              font.getStringWidthFloat (source), font.getStringWidthFloat (painted),
                              font.getHeight(), font.getAscent(), font.getDescent(), font.getExtraKerningFactor() });
    }
    const juce::StringArray& texts() const noexcept { return entries; }
    const std::vector<juce::Rectangle<float>>& areas() const noexcept { return placed; }
    void clear() noexcept { entries.clearQuick(); placed.clear(); overwide.clearQuick(); measured.clear(); }
    // Text and area logged before JUCE draws are not proof the glyphs fit.
    void noteOverwideLine (const juce::String& value) { overwide.addIfNotAlreadyThere (value); }
    bool hasOverwideLine (const juce::String& value) const { return overwide.contains (value); }
    void add (const juce::String& text, juce::Rectangle<float> area = {}) { entries.add (text); placed.push_back (area); }

private:
    juce::StringArray entries, overwide;
    std::vector<juce::Rectangle<float>> placed;
    bool captureNative = false;
    std::vector<NativeTextMetric> measured;
    ShownTextLog* outer = nullptr;
    JUCE_DECLARE_NON_COPYABLE (ShownTextLog)
};
}
