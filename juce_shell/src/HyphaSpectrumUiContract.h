#pragma once

#include <array>

namespace hypha::ui_contract
{
    constexpr bool deltaBlockedByMidSide (bool frequencyDomain,
                                          bool psbObservation,
                                          bool midSideObservation) noexcept
    {
        return frequencyDomain && ! psbObservation && midSideObservation;
    }

    static_assert (deltaBlockedByMidSide (true, false, true));
    static_assert (! deltaBlockedByMidSide (false, false, true));
    constexpr bool showLockedBandTrust (bool clearing, bool absolute, bool midSide, bool current,
                                        float focusHz, float minHz, float maxHz) noexcept
    {
        return ! clearing && ! absolute && ! midSide && current && minHz > 0.0f && maxHz > minHz
            && minHz <= focusHz && focusHz <= maxHz;
    }
    constexpr int spectrumPresentationHz = 30;
    // Curve presentation follows VBlank; the source acquisition remains 30 Hz.
    constexpr int perceptualCurvePresentationHz = 5;
    constexpr int analysisNumericPresentationHz = 2;
    constexpr int spectrumToggleWidth = 84;
    constexpr int spectrumToggleHeight = 21;
    constexpr int spectrumTitleGap = 8;
    constexpr int spectrumSizeToggleGap = 6;
    constexpr int spectrumSizeToggleWidth = 46;
    constexpr int analysisMetersToggleWidth = 54;
    constexpr int analysisModeToggleWidth = 46;
    constexpr int analysisSizeToggleWidth = 40;
    constexpr int analysisHeaderGap = 4;

    struct SpectrumSizePreset
    {
        int width;
        int height;
        const char* buttonText;
        const char* tooltip;
    };

    constexpr std::array<SpectrumSizePreset, 5> spectrumSizePresets {{
        { 300, 200, "100%", "Analysis size: 100%" },
        { 375, 250, "125%", "Analysis size: 125%" },
        { 450, 300, "150%", "Analysis size: 150%" },
        { 600, 400, "200%", "Analysis size: 200%" },
        { 900, 600, "300%", "Analysis size: 300% inspection view" },
    }};

    constexpr int spectrumPlotLeftInset = 24;
    constexpr int spectrumPlotRightInset = 25;
    constexpr int spectrumPlotTopInset = 6;
    constexpr int spectrumPlotBottomInset = 12;
    // Analysis is still usable at the 300 x 200 host size. Geometry keeps its exact preset
    // scale, while type receives a readability floor and a small proportional lift at every
    // size. This is presentation-only and never changes the analysis cadence or values.
    constexpr float analysisTextScale (float visualScale) noexcept
    {
        const float proportional = 1.5f + (visualScale - 1.0f) * 0.25f;
        return proportional < 1.5f ? 1.5f : proportional > 2.0f ? 2.0f : proportional;
    }

    // LIVE uses one shared time field, but its three unrelated units must not collapse into the
    // same upper strip. The original fixed value ranges remain intact; only their optical bands
    // are distributed through the field. Slight overlap keeps the result one cockpit surface,
    // rather than three boxed charts.
    constexpr float absoluteLufsBandTop = 0.01f;
    constexpr float absoluteLufsBandBottom = 0.49f;
    constexpr float absolutePeakBandTop = 0.26f;
    constexpr float absolutePeakBandBottom = 0.74f;
    constexpr float absoluteSharpnessBandTop = 0.51f;
    constexpr float absoluteSharpnessBandBottom = 0.99f;
    constexpr float absolutePlotTopInset = 2.0f;
    constexpr float absolutePlotBottomInset = 5.0f;
    constexpr float spectrumLegendFontHeight = 8.5f;
    constexpr int spectrumLegendTop = 1;
    constexpr int spectrumLegendHeight = 10;
    constexpr int spectrumDeltaModeWidth = 72;
    constexpr int spectrumDeltaModeTop = 17;
    constexpr int spectrumDeltaLegendLabelX = 3;
    constexpr int spectrumDeltaLegendLabelWidth = 12;
    constexpr int spectrumPreLegendSampleWidth = 0;
    constexpr int spectrumPreLegendLabelX = 19;
    constexpr int spectrumPreLegendLabelWidth = 20;
    constexpr int spectrumPostLegendSampleWidth = 0;
    constexpr int spectrumPostLegendLabelX = 45;
    constexpr int spectrumPostLegendLabelWidth = 28;
    constexpr float spectrumPreStrokeWidth = 1.10f;
    constexpr float spectrumPreCurveAlpha = 0.92f;
    constexpr float spectrumPostGlowStrokeWidth = 2.60f;
    constexpr float spectrumPostGlowAlpha = 0.05f;
    constexpr float spectrumPostStrokeWidth = 1.10f;
    constexpr float spectrumPostCurveAlpha = 0.70f;
    constexpr float guideBandActiveTopAlpha = 0.16f;
    constexpr float guideBandActiveBottomAlpha = 0.025f;
    constexpr float guideBandGlowAlpha = 0.105f;
    constexpr float guideBandActiveStrokeAlpha = 0.90f;
    constexpr float guideBandCueStrokeAlpha = 0.36f;
    constexpr float spectrumDeltaLegendAlpha = 0.98f;
    constexpr float spectrumPreLegendAlpha = 0.92f;
    constexpr float spectrumPostLegendAlpha = 0.90f;
    constexpr int spectrumHoverReadoutWidth = 130;
    constexpr int spectrumFocusReadoutWidth = 142;
    constexpr int spectrumExpandedReadoutWidth = 256;
    constexpr int spectrumHoverReadoutHeight = 15;
    constexpr int spectrumHoverReadoutInset = 2;
    constexpr int spectrumHoverFrequencyX = 6;
    constexpr int spectrumHoverFrequencyWidth = 60;
    constexpr int spectrumHoverDeltaX = 68;
    constexpr int spectrumHoverDeltaWidth = 56;
    constexpr int spectrumExpandedFrequencyX = 6;
    constexpr int spectrumExpandedFrequencyWidth = 64;
    constexpr int spectrumExpandedPreX = 72;
    constexpr int spectrumExpandedPreWidth = 58;
    constexpr int spectrumExpandedPostX = 130;
    constexpr int spectrumExpandedPostWidth = 64;
    constexpr int spectrumExpandedDeltaX = 194;
    constexpr int spectrumExpandedDeltaWidth = 50;
    constexpr float spectrumHoverReadoutRadius = 4.5f;
    constexpr float spectrumHoverLineWidth = 0.75f;
    constexpr int spectrumFocusClearWidth = 12;
    constexpr int spectrumMidSideCompactReadoutWidth = 224;
    constexpr int spectrumChannelModeTop = 1;
    constexpr int spectrumChannelModeHeight = 13;
    constexpr int spectrumChannelModeGap = 2;
    constexpr std::array<int, 3> spectrumChannelModeWidths { 20, 26, 30 };
    constexpr std::array<int, 4> spectrumDisplayModeWidths { 20, 26, 30, 32 };
    constexpr float spectrumMidSideStrokeWidth = 1.25f;
    constexpr int spectrumLegendAfterChannelModes = 84;
    constexpr int spectrumMarkWidth = 42;
    constexpr int spectrumMarkClearWidth = 11;
    constexpr int spectrumSubviewWidth = 44;
    constexpr int spectrumLowWidth = 24;
    constexpr int spectrumSubviewGap = 4;
    // MARK is one frozen full-band reference. It must remain visibly distinct from PRE/POST
    // while staying below the live 2.15 px Δ curve, which also owns fill and glow.
    constexpr float spectrumMarkCurveAlpha = 0.88f;
    // POST peak hold: the curve and its legend word share one colour, COL_FLORA_BR at this alpha.
    constexpr float spectrumHoldAlpha = 0.58f;
    constexpr float spectrumMarkStrokeWidth = 1.50f;
    constexpr float spectrumMarkEdgeWidth = 4.6f, spectrumMarkEdgeAlpha = 0.42f;
    constexpr float spectrumMarkButtonInactiveAlpha = 0.78f;
    constexpr float spectrumMarkButtonActiveAlpha = 0.98f;
    constexpr float spectrumMarkButtonInactiveBorderAlpha = 0.34f;
    constexpr float spectrumMarkButtonActiveBorderAlpha = 0.82f;
    constexpr float spectrumMarkButtonActiveFillAlpha = 0.13f;
    // Focus Trail is a selected-band work surface, not a miniature copy of the ±24 dB FREQ
    // overview. Its fixed ±12 dB scale keeps ordinary EQ moves legible without an auto-ranging
    // axis that would make two identical changes look different.
    constexpr float spectrumFocusTrailRangeDb = 12.0f;
    constexpr float spectrumFocusTrailCompactHeight = 24.0f;
    constexpr float spectrumFocusTrailMediumHeight = 38.0f;
    constexpr float spectrumFocusTrailLargeHeight = 54.0f;
    constexpr float spectrumFocusTrailAxisGap = 12.0f;
    constexpr float spectrumFocusTrailInset = 3.0f;
    constexpr float spectrumFocusTrailRadius = 4.0f;
    constexpr float spectrumFocusTrailStrokeWidth = 1.35f;
    constexpr std::array<float, 25> spectrumTipAlpha {
        0.0f, 0.012f, 0.025f, 0.037f, 0.05f, 0.065f, 0.08f,
        0.098f, 0.115f, 0.132f, 0.15f, 0.17f, 0.19f,
        0.212f, 0.235f, 0.258f, 0.28f, 0.302f, 0.325f,
        0.345f, 0.365f, 0.383f, 0.40f, 0.415f, 0.43f };

    constexpr float spectrumStrokeScale (float visualScale) noexcept
    {
        return visualScale < 1.125f ? 1.0f
             : visualScale < 1.375f ? 1.12f
                                    : 1.22f;
    }

    constexpr float spectrumGlowScale (float visualScale) noexcept
    {
        return visualScale < 1.125f ? 1.0f
             : visualScale < 1.375f ? 1.08f
                                    : 1.15f;
    }

    constexpr float spectrumFocusTrailHeight (float visualScale) noexcept
    {
        return visualScale < 1.125f ? spectrumFocusTrailCompactHeight
             : visualScale < 1.375f ? spectrumFocusTrailMediumHeight
                                    : spectrumFocusTrailLargeHeight;
    }

    constexpr const char* spectrumShowTooltip = "Show POST - PRE analysis";
    constexpr const char* spectrumHideTooltip = "Return to meters";
    constexpr int spectrumTooltipMaximumCharacters = 25;

    constexpr const char* spectrumTooltip (bool spectrumMode) noexcept
    {
        return spectrumMode ? spectrumHideTooltip : spectrumShowTooltip;
    }
}
