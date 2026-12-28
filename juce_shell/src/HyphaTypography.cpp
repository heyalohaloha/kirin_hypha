#include "HyphaKeptArt.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#if KIRIN_HYPHA_KIMERA_EMBEDDED
 #include "BinaryData.h"
#endif
#if JUCE_MAC
 #include <CoreText/CoreText.h>
#endif

namespace hypha
{
namespace
{
juce::Typeface::Ptr embeddedKimeraTypeface()
{
#if KIRIN_HYPHA_KIMERA_EMBEDDED
    return *kept_art::Store::get<juce::Typeface::Ptr> (kept_art::Item::embeddedTypeface, []
    {
        return juce::Typeface::createSystemTypefaceFor (
            BinaryData::KMRWaldenburgBook_otf,
            static_cast<size_t> (BinaryData::KMRWaldenburgBook_otfSize));
    });
#else
    return {};
#endif
}

juce::Typeface::Ptr installedKimeraTypeface()
{
    return *kept_art::Store::get<juce::Typeface::Ptr> (kept_art::Item::installedTypeface, []
    {
        const auto names = juce::Font::findAllTypefaceNames();
        if (! names.contains (ui_contract::kimeraFontFamily, true))
            return juce::Typeface::Ptr {};
        const juce::Font request (ui_contract::kimeraFontFamily, 16.0f, juce::Font::plain);
        const auto resolved = juce::Typeface::createSystemTypefaceFor (request);
        return resolved != nullptr && resolved->getName().containsIgnoreCase ("Waldenburg")
             ? resolved : juce::Typeface::Ptr {};
    });
}

juce::Typeface::Ptr kimeraTypeface()
{
    if (const auto embedded = embeddedKimeraTypeface())
        return embedded;
    return installedKimeraTypeface();
}

juce::Font fallbackFont (const char* family, float height)
{
    return juce::Font (family, height, juce::Font::plain);
}

juce::String nativeTextFontFamily()
{
    static const auto family = []
    {
        const auto installed = juce::Font::findAllTypefaceNames();
#if JUCE_WINDOWS
        const std::array candidates { "Yu Gothic UI", "Meiryo UI", "Segoe UI" };
#elif JUCE_MAC
        const std::array candidates { ".Hiragino Kaku Gothic Interface", "Hiragino Sans" };
#else
        const std::array candidates { "Noto Sans CJK JP", "Noto Sans", "DejaVu Sans" };
#endif
        for (const auto* candidate : candidates)
            if (installed.contains (candidate, true))
                return juce::String { candidate };
        return juce::Font::getDefaultSansSerifFontName();
    }();
    return family;
}

juce::Font makeLabelFont (float height)
{
    height = juce::jmax (11.0f, height);
    if (const auto typeface = kimeraTypeface())
        return juce::Font (typeface).withHeight (height);
    return fallbackFont (nativeFallbackLabelFontFamily(), height);
}

juce::Font makeMonoFont (float height)
{
    height = juce::jmax (11.0f, height);
    if (const auto typeface = kimeraTypeface())
        return juce::Font (typeface).withHeight (height);
    return fallbackFont (nativeFallbackMonoFontFamily(), height);
}

#if JUCE_MAC
bool hasReadableHiraginoWeight()
{
    static const auto available = juce::Font::findAllTypefaceStyles ("Hiragino Sans").contains ("W3");
    return available;
}

juce::Font makeReadableHiraginoFont (float height)
{
    return juce::Font ("Hiragino Sans", "W3", juce::jmax (11.0f, height)).withExtraKerningFactor (-0.03f);
}
#endif

juce::Font makeNativeTextFont (float height)
{
   #if JUCE_MAC
    // The default native text keeps its platform face; explicit ivory notices use W3 below.
    if (nativeTextFontFamily() == "Hiragino Sans" && hasReadableHiraginoWeight())
        return makeReadableHiraginoFont (height);
   #endif
    return juce::Font (nativeTextFontFamily(), juce::jmax (11.0f, height),
                       juce::Font::plain);
}
}

const char* nativeFallbackLabelFontFamily() noexcept
{
#if JUCE_WINDOWS
    return ui_contract::windowsFallbackLabelFontFamily;
#else
    return ui_contract::fallbackLabelFontFamily;
#endif
}

const char* nativeFallbackMonoFontFamily() noexcept
{
#if JUCE_WINDOWS
    return ui_contract::windowsFallbackMonoFontFamily;
#else
    return ui_contract::fallbackMonoFontFamily;
#endif
}

bool usingKimeraTypography() noexcept
{
    return kimeraTypeface() != nullptr;
}

bool requiresNativeTextFont (const juce::String& text) noexcept
{
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
        if (*cursor > static_cast<juce::juce_wchar> (0x024f))
            return true;
    return false;
}

bool requiresJapaneseGlyphs (const juce::String& text) noexcept
{
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
    {
        const auto character = *cursor;
        if ((character >= 0x3000 && character <= 0x30ff)      // CJK punctuation, kana
            || (character >= 0x31f0 && character <= 0x31ff)   // katakana extensions
            || (character >= 0x3400 && character <= 0x4dbf)   // CJK extension A
            || (character >= 0x4e00 && character <= 0x9fff)   // CJK unified ideographs
            || (character >= 0xf900 && character <= 0xfaff)   // CJK compatibility ideographs
            || (character >= 0xff00 && character <= 0xffef)   // full-width and half-width forms
            || (character >= 0x20000 && character <= 0x3134f) // CJK extensions B to G (𠮷 is U+20BB7)
            || (character >= 0x2f800 && character <= 0x2fa1f)) // CJK compatibility supplement
            return true;
    }
    return false;
}

// JUCE 7 on macOS draws a character the chosen font lacks with another font's glyph number, so an
// emoji such as 🎧 came out as the full-width "４" (GLYPH/DIAG.md). Every character above the
// BMP that is not a kanji the Japanese font carries is shown as "□" instead; the stored value
// and every comparison keep the original text.
juce::String displayableText (const juce::String& text)
{
    bool needed = false;
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
        if (*cursor >= 0x10000 && ! requiresJapaneseGlyphs (juce::String::charToString (*cursor))) { needed = true; break; }
    if (! needed) return text;
    juce::String shown;
    shown.preallocateBytes (static_cast<std::size_t> (text.getNumBytesAsUTF8()));
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
    {
        const auto character = *cursor;
        shown += character >= 0x10000 && ! requiresJapaneseGlyphs (juce::String::charToString (character))
            ? juce::String::charToString (static_cast<juce::juce_wchar> (0x25a1)) : juce::String::charToString (character);
    }
    return shown;
}

bool sameFaceHasGlyph (const juce::Font& font, juce::juce_wchar character)
{
   #if JUCE_MAC
    // JUCE 7's CoreText shaping can return a fallback face's glyph ID, and JUCE can then
    // draw that ID with the original face (a seemingly valid slash). Query the cmap of
    // the exact family/PostScript face, not a shaped/fallback glyph run.
    const auto requested = font.getTypefacePtr()->getName();
    const auto name = requested.toCFString();
    const auto face = CTFontCreateWithName (name, font.getHeight(), nullptr);
    CFRelease (name);
    if (face == nullptr) return false;
    const auto family = CTFontCopyFamilyName (face);
    const auto postScript = CTFontCopyPostScriptName (face);
    const bool same = (family != nullptr && requested.equalsIgnoreCase (juce::String::fromCFString (family)))
        || (postScript != nullptr && requested.equalsIgnoreCase (juce::String::fromCFString (postScript)));
    const UniChar code = static_cast<UniChar> (character);
    CGGlyph glyph = 0;
    const auto available = same && CTFontGetGlyphsForCharacters (face, &code, &glyph, 1) && glyph != 0;
    if (family != nullptr) CFRelease (family);
    if (postScript != nullptr) CFRelease (postScript);
    CFRelease (face);
    return available;
   #else
    juce::Array<int> glyphs;
    juce::Array<float> offsets;
    font.getGlyphPositions (juce::String::charToString (character), glyphs, offsets);
    return glyphs.size() == 1 && glyphs[0] > 0 && glyphs[0] < 0xffff;
   #endif
}

juce::Font symbolFontLike (const juce::Font& numberFont, juce::juce_wchar character)
{
    if (sameFaceHasGlyph (numberFont, character)) return numberFont;
   #if JUCE_MAC || JUCE_WINDOWS
    return juce::Font ("Arial", numberFont.getHeight(), numberFont.getStyleFlags());
   #else
    return juce::Font (juce::Font::getDefaultSansSerifFontName(),
                       numberFont.getHeight(), numberFont.getStyleFlags());
   #endif
}

juce::Font minimumLabelFont (const juce::Font& contracted, float height, bool fixed)
{
    return fixed || contracted.getHeight() < height ? contracted.withHeight (height) : contracted;
}

juce::Font minimumLabelFont (const presentation::Context& context,
                             typography::TextRole role, typography::Composition composition)
{
    return minimumLabelFont (labelFont (context, role, composition), 12.0f);
}

juce::Font ivorySongFontLike (const juce::Font& contracted)
{
   #if JUCE_MAC
    static const auto hasHiraginoSemibold = juce::Font::findAllTypefaceStyles ("Hiragino Sans").contains ("W6");
    if (hasHiraginoSemibold)
        return juce::Font ("Hiragino Sans", "W6", contracted.getHeight());
   #endif
    return nativeTextFontLike (contracted).boldened();
}

juce::Font ivoryNoticeFontLike (const juce::Font& contracted)
{
   #if JUCE_MAC
    if (hasReadableHiraginoWeight()) return makeReadableHiraginoFont (contracted.getHeight());
   #endif
    return nativeTextFontLike (contracted);
}

juce::Font nativeTextFontLike (const juce::Font& contracted)
{
    return makeNativeTextFont (contracted.getHeight());
}

juce::Font labelFont (const presentation::Context& context,
                      typography::TextRole role,
                      typography::Composition composition)
{
    return makeLabelFont (typography::resolve (context, role, composition).fontHeight);
}

juce::Font labelFont (const juce::Font& contracted, float exactHeight)
{
    return contracted.withHeight (exactHeight);
}

juce::Font labelFont (const presentation::Context& context, typography::BlindImageText role, int nameSize)
{
    jassert (context.output == presentation::OutputTarget::capture);
    juce::ignoreUnused (context);
    return makeLabelFont (typography::blindImageFontHeight (role, nameSize));
}

juce::Font monoFont (const presentation::Context& context,
                     typography::TextRole role,
                     typography::Composition composition)
{
    return makeMonoFont (typography::resolve (context, role, composition).fontHeight);
}

juce::Font nativeTextFont (const presentation::Context& context,
                           typography::TextRole role,
                           typography::Composition composition)
{
    return makeNativeTextFont (typography::resolve (context, role, composition).fontHeight);
}

juce::Font displayTextFont (const juce::String& text,
                            const presentation::Context& context,
                            typography::TextRole role,
                            typography::Composition composition)
{
    return requiresNativeTextFont (text) ? nativeTextFont (context, role, composition)
                                         : labelFont (context, role, composition);
}

namespace
{
juce::Font withBlindResultDensity (const juce::Font& font, float scale)
{
    const auto height = font.getHeight();
    return font.withHeight (juce::jmax (juce::jmin (12.0f, height), height * scale));
}
}

juce::Font nativeTextFont (const presentation::Context& context,
                           typography::TextRole role,
                           typography::Composition composition, float densityScale)
{
    return withBlindResultDensity (nativeTextFont (context, role, composition), densityScale);
}

juce::Font displayTextFont (const juce::String& text,
                            const presentation::Context& context,
                            typography::TextRole role,
                            typography::Composition composition, float densityScale)
{
    return withBlindResultDensity (displayTextFont (text, context, role, composition), densityScale);
}

juce::Font displayTextFont (const juce::String& text,
                            const presentation::Context& context,
                            typography::TextRole role,
                            typography::Composition composition,
                            juce::Rectangle<float> area, bool tabular)
{
    const auto font = displayTextFont (text, context, role, composition);
    const auto width = tabular ? tabularTextWidth (font, text)
                               : text_style::shownWidth (font, text, text_style::LabelPolicy::fixed);
    const auto ratio = juce::jmin (1.0f, area.getWidth() / juce::jmax (1.0f, width),
                                 area.getHeight() / juce::jmax (1.0f, font.getHeight()));
    return font.withHeight (font.getHeight() * juce::jmax (0.01f, ratio));
}

float tabularTextWidth (const juce::Font& font, const juce::String& text)
{
    float digitCell = 0.0f;
    for (juce::juce_wchar digit = '0'; digit <= '9'; ++digit)
        digitCell = juce::jmax (digitCell,
            font.getStringWidthFloat (juce::String::charToString (digit)));

    float width = 0.0f;
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
    {
        const auto character = *cursor;
        width += character >= '0' && character <= '9'
               ? digitCell
               : font.getStringWidthFloat (juce::String::charToString (character));
    }
    return width;
}

void drawTabularText (juce::Graphics& graphics,
                      const juce::Font& font,
                      const juce::String& text,
                      juce::Rectangle<float> area,
                      juce::Justification justification)
{
    const auto width = tabularTextWidth (font, text);
    float x = area.getX();
    if (justification.testFlags (juce::Justification::horizontallyCentred))
        x += (area.getWidth() - width) * 0.5f;
    else if (justification.testFlags (juce::Justification::right))
        x += area.getWidth() - width;

    float digitCell = 0.0f;
    for (juce::juce_wchar digit = '0'; digit <= '9'; ++digit)
        digitCell = juce::jmax (digitCell,
            font.getStringWidthFloat (juce::String::charToString (digit)));

    const juce::Rectangle<float> ink (x, area.getY(), width, area.getHeight());
    graphics.setFont (font);
    const juce::Justification cellJustification (
        juce::Justification::horizontallyCentred | justification.getOnlyVerticalFlags());
    for (auto cursor = text.getCharPointer(); ! cursor.isEmpty(); ++cursor)
    {
        const auto character = *cursor;
        const auto glyph = juce::String::charToString (character);
        const auto advance = character >= '0' && character <= '9'
                           ? digitCell : font.getStringWidthFloat (glyph);
        graphics.drawText (glyph,
                           juce::Rectangle<float> { x, area.getY(), advance, area.getHeight() },
                           cellJustification, false);
        x += advance;
    }
    if (area.contains (ink))
        text_style::observePaintedTabularText (graphics, text, ink);
    if (width > area.getWidth() + 0.5f) text_style::noteOverwideTabularText (text);
}
}
