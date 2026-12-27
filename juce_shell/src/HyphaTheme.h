#pragma once
#include "HyphaDisplayNumber.h"

#include "HyphaDisplayDecimal.h"
#include <cmath>
#include "HyphaDisplayDecimal.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include "HyphaUiContract.h"
#include "HyphaTypographyContract.h"

// B-054: element-for-element port of crates/hypha_gui/{common,led}.rs into JUCE. Colour comes
// only from HyphaUiContract.h (no new colours hardcoded). No red / pure white (#ffffff) / neon
// (品位原則 / G-72-10). Formatting/colour helpers mirror common.rs (fmt_val / fmt_delta /
// val_color / tp_color / tp_over); breathe()/dim() mirror led.rs.
namespace hypha
{
    // ── product palette (HyphaUiContract.h) ──────────────────────────────────────────────
    // 2026-09-26: warm black, champagne gold for POST values, ice cyan for differences, motion and
    // selection, ivory numerals. Wide areas and long lines use only these; the remaining hues
    // (copper, lilac) are small marks. The legacy egui palette.rs is not shipped and not mirrored.
    inline const juce::Colour BG            { ui_contract::background }; // #16110D warm black
    inline const juce::Colour COL_NORMAL    { ui_contract::normal }; // #E8E2D8 values / title (not pure white)
    inline const juce::Colour COL_OBSERVATORY_VALUE { ui_contract::observatoryValue };
    inline const juce::Colour COL_MUTED     { ui_contract::muted }; // #6B6158 labels / units / "---"
    // Readable text tiers are derived from the fixed palette. COL_MUTED remains reserved for
    // unavailable values, disabled controls, and non-text geometry; it is too quiet for small
    // explanatory copy on the cockpit background.
    inline const juce::Colour COL_TEXT_SECONDARY {
        COL_MUTED.interpolatedWith (COL_NORMAL, 0.30f) };
    inline const juce::Colour COL_TEXT_TERTIARY {
        COL_MUTED.interpolatedWith (COL_NORMAL, 0.22f) };
    inline const juce::Colour COL_FLORA     { ui_contract::flora }; // #C9A15A name / flora line / Recording / preset LED
    inline const juce::Colour COL_FLORA_BR  { ui_contract::floraBright }; // #F3D7A0 TP > -1.0 dBTP
    inline const juce::Colour COL_GUIDE     { ui_contract::guideGold };
    inline const juce::Colour COL_GUIDE_BR  { ui_contract::guideGoldBright };
    inline const juce::Colour COL_SPECTRUM_DELTA { ui_contract::spectrumDelta };
    inline const juce::Colour COL_SPECTRUM_DELTA_BR { ui_contract::spectrumDeltaBright };
    inline const juce::Colour COL_SPECTRUM_PRE { ui_contract::spectrumPre };
    inline const juce::Colour COL_SPECTRUM_POST { ui_contract::spectrumPost };
    inline const juce::Colour COL_SPECTRUM_MID { ui_contract::spectrumMid };
    inline const juce::Colour COL_SPECTRUM_SIDE { ui_contract::spectrumSide };
    inline const juce::Colour COL_SHARPNESS { ui_contract::sharpness };
    // True peak keeps the cyan of the VU TP rail on every page, so a TP line or mark never
    // wears the champagne of M. Above 0 dBTP it brightens to the pale ice of the same family.
    inline const juce::Colour COL_TRUE_PEAK { ui_contract::spectrumDelta };
    inline const juce::Colour COL_TRUE_PEAK_BR { ui_contract::spectrumDeltaBright };
    inline const juce::Colour COL_COPPER { ui_contract::copper };
    inline const juce::Colour COL_LED_BLUE  { ui_contract::ledBlue }; // #4488CC WatchBreathing
    inline const juce::Colour COL_LED_GREEN { ui_contract::ledGreen }; // #4CC07A RecordStandby / RecordActive
    inline const juce::Colour COL_LED_YELLOW{ ui_contract::ledYellow }; // #CCAA44 Error (measure thread)
    inline const juce::Colour COL_LED_GREY  { ui_contract::ledGrey }; // #555558 Idle

    // Field / button background fill. NOT a new palette colour: derived from BG (lifted
    // slightly). egui styles widgets via framework visuals — palette.rs has no widget-bg
    // constant — so we derive one from BG here (single derivation). Still far from #ffffff
    // (Dark Cockpit). Defined after BG so its static initialisation is sequenced after it.
    inline const juce::Colour kFieldFill = BG.brighter (0.05f);

    // ── typography ────────────────────────────────────────────────────────────────────
    // Both functions resolve to paid Kimera Waldenburg Book when a licensed typeface is embedded.
    // `monoFont` names the measurement role, not a second family. Numeric painters give its digits
    // fixed cells because JUCE 7 cannot request the font's OpenType `tnum` feature directly.
    juce::Font labelFont (const presentation::Context&, typography::TextRole,
                          typography::Composition = typography::Composition::shell);
    // Preserve the face of a semantic label when an existing layout owns an exact pixel height.
    juce::Font labelFont (const juce::Font& contracted, float exactHeight);
    juce::Font labelFont (const presentation::Context&, typography::BlindImageText, int nameSize = 34);
    juce::Font monoFont (const presentation::Context&, typography::TextRole,
                         typography::Composition = typography::Composition::shell);
    juce::Font nativeTextFont (const presentation::Context&, typography::TextRole,
                               typography::Composition = typography::Composition::shell);
    juce::Font displayTextFont (const juce::String&, const presentation::Context&,
                                typography::TextRole,
                                typography::Composition = typography::Composition::shell);
    // BLIND result density keeps the selected face and only reduces its height when needed.
    juce::Font nativeTextFont (const presentation::Context&, typography::TextRole,
                               typography::Composition, float densityScale);
    juce::Font displayTextFont (const juce::String&, const presentation::Context&,
                                typography::TextRole, typography::Composition, float densityScale);
    // A long state or legend may fit its own cell without changing the role's normal font.
    juce::Font displayTextFont (const juce::String&, const presentation::Context&,
                                typography::TextRole, typography::Composition,
                                juce::Rectangle<float>, bool tabular = false);
    bool requiresNativeTextFont (const juce::String& text) noexcept;
    // Japanese screen text (INV-S40): kana, kanji and full-width forms, which the label fonts do
    // not carry. Only such text changes font, so English is drawn exactly as before.
    bool requiresJapaneseGlyphs (const juce::String& text) noexcept;
    // Screen copy of a value: characters no shipped font carries (emoji and other non-CJK characters
    // above the BMP) become "□" so they are never drawn as another character. Display only.
    juce::String displayableText (const juce::String& text);
    // The system's Japanese-capable text font at the height of a font the contract already chose.
    juce::Font nativeTextFontLike (const juce::Font& contracted);
    juce::Font ivorySongFontLike (const juce::Font& contracted);
    juce::Font ivoryNoticeFontLike (const juce::Font& contracted);
    // Common text floor; the overload also keeps legacy fixed-size panels on their original face.
    juce::Font minimumLabelFont (const presentation::Context&, typography::TextRole, typography::Composition);
    juce::Font minimumLabelFont (const juce::Font& contracted, float height, bool fixed = false);
    bool sameFaceHasGlyph (const juce::Font&, juce::juce_wchar character);
    juce::Font symbolFontLike (const juce::Font& contracted, juce::juce_wchar character);
    bool usingKimeraTypography() noexcept;
    const char* nativeFallbackLabelFontFamily() noexcept;
    const char* nativeFallbackMonoFontFamily() noexcept;
    float tabularTextWidth (const juce::Font&, const juce::String&);
    void drawTabularText (juce::Graphics&, const juce::Font&, const juce::String&,
                          juce::Rectangle<float>, juce::Justification);

    // UI symbols built from codepoints avoid the narrow-string Windows code-page path.
    inline juce::String delta() { return juce::String::charToString ((juce::juce_wchar) 0x0394); }
    inline juce::String emDash() { return juce::String::charToString ((juce::juce_wchar) 0x2014); }

    // ── common.rs: value/delta formatting (1 decimal, "---" for a missing or nonfinite value) ──────────────────
    inline juce::String fmtVal (double v)
    {
        if (! std::isfinite (v)) return "---";
        return hypha::display_number::fixedAscii (display_decimal::rounded (v, 1), 1);
    }

    inline juce::String fmtDelta (double v)
    {
        if (! std::isfinite (v)) return "---";
        const auto rounded = display_decimal::rounded (v, 1);
        return (rounded >= 0.0 ? "+" : "") + hypha::display_number::fixedAscii (rounded, 1);
    }

    // val_color: Some -> COL_NORMAL, None -> COL_MUTED.
    inline juce::Colour valColour (double v) { return std::isnan (v) ? COL_MUTED : COL_NORMAL; }

    constexpr double truePeakEmphasisThresholdDbtp = -1.0;

    // tp_over: tp.is_some() && tp > the shared visual emphasis threshold.
    inline bool tpOver (double v)
    {
        return ! std::isnan (v) && v > truePeakEmphasisThresholdDbtp;
    }

    // tp_color: > -1.0 -> COL_FLORA_BR ; Some -> COL_NORMAL ; None -> COL_MUTED.
    inline juce::Colour tpColour (double v)
    {
        if (std::isnan (v)) return COL_MUTED;
        return tpOver (v) ? COL_FLORA_BR : COL_NORMAL;
    }

    // ── led.rs: dim() / breathe() ──────────────────────────────────────────────────────────
    inline juce::Colour dim (juce::Colour c, float f)
    {
        auto ch = [f] (juce::uint8 v) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt ((float) v * f)); };
        return juce::Colour (ch (c.getRed()), ch (c.getGreen()), ch (c.getBlue()));
    }

    // breathe(base, t, period, minF, maxF): sin_01 = (sin(2π t / period) + 1) * 0.5 ;
    // factor = minF + (maxF - minF) * sin_01 ; dim each channel by factor.
    inline juce::Colour breathe (juce::Colour base, double t, double period, float minF, float maxF)
    {
        const double sin01 = (std::sin (juce::MathConstants<double>::twoPi * t / period) + 1.0) * 0.5;
        const float  factor = minF + (maxF - minF) * (float) sin01;
        return dim (base, factor);
    }

    // ── exact hover help strings (common.rs / editor.rs). em dash = U+2014, UTF-8. ──────────
    inline juce::String helpLufsM() { return juce::CharPointer_UTF8 ("Momentary Loudness \xe2\x80\x94 ITU BS.1770 (LUFS)"); }
    inline juce::String helpLufsS() { return juce::CharPointer_UTF8 ("Short-term Loudness \xe2\x80\x94 ITU BS.1770, 3 s (LUFS)"); }
    inline juce::String helpTp()    { return juce::CharPointer_UTF8 ("True Peak \xe2\x80\x94 inter-sample peak, ITU BS.1770 (dBTP)"); }
    inline juce::String helpCrest() { return juce::CharPointer_UTF8 ("Crest Factor \xe2\x80\x94 peak vs RMS difference (dB)"); }
    inline juce::String helpPsr()   { return juce::CharPointer_UTF8 ("Peak to Short-term Loudness Ratio (dB)"); }
    inline juce::String helpN()     { return juce::CharPointer_UTF8 ("Loudness \xe2\x80\x94 Zwicker model, ISO 532-1 (sone)"); }
    inline juce::String helpSharp() { return juce::CharPointer_UTF8 ("Sharpness \xe2\x80\x94 high-frequency content weighting,\nDIN 45692 (acum)"); }
}
