#include "HyphaDisplayNumber.h"
#include "HyphaCurveRuns.h"
#include "HyphaReferenceVersionPage.h"
#include "HyphaReferenceChartReading.h"
#include "HyphaReferenceAComparison.h"
#include "HyphaReferenceBlauertZones.h"
#include "HyphaReferenceFrequencyTicks.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferenceRangeStrips.h"
#include "HyphaReferenceWindowMaterial.h"

#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"
#include "reference_audition/ReferenceBlauertBands.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace hypha::reference_ui
{
namespace
{
constexpr int minimumPairFrames = 30;  // 位置合わせで対応した A・V が 3 秒に満たないあいだは比べない

float dbY (double db, juce::Rectangle<float> area)
{
    constexpr double minimumDb = -120.0, maximumDb = 6.0;  // HyphaReferenceVisuals と同じ縦軸
    return area.getBottom() - static_cast<float> ((juce::jlimit (minimumDb, maximumDb, db) - minimumDb) / (maximumDb - minimumDb))
        * area.getHeight();
}

float logX (double hz, juce::Rectangle<float> area, double maximumHz)
{
    constexpr double minimumHz = 20.0;
    const auto normalized = std::log (juce::jlimit (minimumHz, maximumHz, hz) / minimumHz) / std::log (maximumHz / minimumHz);
    return area.getX() + static_cast<float> (normalized) * area.getWidth();
}

juce::Path medianPath (const reference_audition::KirinSpectrumWindow& window, double shift, juce::Rectangle<float> area,
                       double maximumHz)
{
    curve_runs::Trace trace;
    for (size_t index = 0; index < window.centersHz.size() && index < window.medianDb.size(); ++index)
    {
        if (window.centersHz[index] > maximumHz * 1.12) break;  // 描く幅の外（次の帯域の手前まで）
        const juce::Point<float> point { logX (window.centersHz[index], area, maximumHz), dbY (window.medianDb[index] + shift, area) };
        trace.add (point);
    }
    return trace.path();
}

bool has (const std::vector<juce::String>& views, const char* name)
{
    return std::find (views.begin(), views.end(), juce::String (name)) != views.end();
}
}

const std::vector<VersionTab>& versionTabs()
{
    static const std::vector<VersionTab> tabs {
        { "whole", "WHOLE", {} },
        { "v-tone", "TONE", { "spectrum_full" } },
        { "v-dynamics", "DYNAMICS", { "dynamics", "transient" } },  // クレストと音量の動き・アタックと立ち上がり
        { "v-stereo", "STEREO", { "stereo" } },
        { "v-low", "LOW END", { "spectrum_low" } },
        { "v-movement", "MOVEMENT", { "version_movement" } },
        { "v-attack", "ATTACK", { "version_attack" } },
        { "v-onset", "ONSET", { "version_onset" } },
        { "v-correlation", "CORRELATION", { "version_correlation" } },
    };
    static const std::vector<VersionTab> japanese {
        { "whole", juce::String::fromUTF8 (u8"全体"), {} },
        { "v-tone", juce::String::fromUTF8 (u8"音色"), { "spectrum_full" } },
        { "v-dynamics", juce::String::fromUTF8 (u8"ダイナミクス"), { "dynamics", "transient" } },
        { "v-stereo", juce::String::fromUTF8 (u8"ステレオ"), { "stereo" } },
        { "v-low", juce::String::fromUTF8 (u8"低域"), { "spectrum_low" } },
        { "v-movement", juce::String::fromUTF8 (u8"音量変化"), { "version_movement" } },
        { "v-attack", juce::String::fromUTF8 (u8"アタック"), { "version_attack" } },
        { "v-onset", juce::String::fromUTF8 (u8"立ち上がり"), { "version_onset" } },
        { "v-correlation", juce::String::fromUTF8 (u8"相関"), { "version_correlation" } },
    };
    return i18n::current() == i18n::Language::japanese ? japanese : tabs;
}

const VersionTab* findVersionTab (const juce::String& id)
{
    for (const auto& tab : versionTabs())
        if (tab.id == id) return &tab;
    return nullptr;
}

bool sameSectionReady (const reference_audition::VisualTimeline* timeline) noexcept
{
    if (timeline == nullptr || ! timeline->aPairKirin || ! timeline->vPairKirin) return false;
    const auto& a = *timeline->aPairKirin;
    const auto& v = *timeline->vPairKirin;
    const auto finiteMedians = [] (const reference_audition::KirinSpectrumWindow& window) {
        return window.centersHz.size() == window.medianDb.size()
            && std::all_of (window.medianDb.begin(), window.medianDb.end(), [] (float value) { return std::isfinite (value); });
    };
    return a.frames >= minimumPairFrames && v.frames == a.frames
        && reference_audition::blauertBandsAligned (a.centersHz, v.centersHz)
        && finiteMedians (a) && finiteMedians (v);
}

juce::String listeningGuide (char role)
{
    return "BY EAR / PRESS A AND " + juce::String::charToString (static_cast<juce::juce_wchar> (role));
}

void paintVersionSameSection (juce::Graphics& g, juce::Rectangle<int> area, const reference_audition::VisualTimeline* timeline,
                              const juce::String& checkLabel, double gainDb, const std::vector<juce::String>& views,
                              bool listening, presentation::Context context, juce::Point<float> pointer, bool primaryOnly,
                              const juce::String& versionPlays, bool versionAudible)
{
    // 耳で聴き比べる Check（Kirin OS の audition_only）は図を出さず案内（Tone と同じ図を出していた）。表示の分からない
    // Check（古い Kirin OS が表示を送らない）は今までどおり全帯域のスペクトル。
    const bool spectral = ! listening && (views.empty() || has (views, "spectrum_full") || has (views, "spectrum_low") || has (views, "balance"));
    const bool lowOnly = has (views, "spectrum_low") && ! has (views, "spectrum_full");
    // Dynamics・Loudness・Stereo・Waveform・Transient の Check：同じ区間の A と V の範囲の帯と時間の線（2026-10-04）。
    std::vector<juce::String> stripViews;
    if (! listening && ! spectral)
        for (const auto& view : views)
            if ((rangeStripBinding (view) || view == "version_movement" || view == "version_attack"
                 || view == "version_onset" || view == "version_correlation") && stripViews.size() < 2)
                stripViews.push_back (view);
    const bool strips = ! stripViews.empty();
    const double maximumHz = lowOnly ? 250.0 : 20'000.0;
    const bool ready = sameSectionReady (timeline);
    const auto shift = std::isfinite (gainDb) ? gainDb : 0.0;
    if (area.getWidth() < 380 || area.getHeight() < 130)
    {
        surface_material::paintObservationWell (g, area.toFloat(), false);
        window_material::paintInterior (g, area.toFloat(), area.toFloat());
        auto content = area.reduced (6, 3);
        g.setFont (labelFont (context, typography::TextRole::status, typography::Composition::visualization));
        g.setColour (COL_NORMAL);
        if (! ready)
        {
            const auto message = versionAudible ? i18n::tr ("V AUDITION") : juce::String ("PLAY A WITH V ALIGNED");
            if (text_style::shownWidth (g.getCurrentFont(), message) <= content.getWidth())
                text_style::drawText (g, message, content, juce::Justification::centred);
            return;
        }
        if (content.getHeight() >= 38)
        {
            auto heading = content.removeFromTop (16);
            g.setColour (COL_FLORA_BR);
            text_style::drawText (g, "A", heading.removeFromLeft (14), juce::Justification::centredLeft);
            g.setColour (COL_SPECTRUM_DELTA);
            text_style::drawText (g, "V", heading.removeFromLeft (14), juce::Justification::centredLeft);
            g.setColour (COL_NORMAL);
            const auto summary = strips ? juce::String() : ! std::isfinite (gainDb) ? juce::String ("LEVEL NOT MATCHED") : checkLabel;
            if (text_style::shownWidth (g.getCurrentFont(), summary) <= heading.getWidth())
                text_style::drawText (g, summary, heading, juce::Justification::centredRight);
        }
        if (spectral && content.getHeight() >= 8)
        {
            const auto chart = content.toFloat();
            g.setColour (COL_FLORA_BR);
            g.strokePath (medianPath (*timeline->aPairKirin, 0.0, chart, maximumHz), juce::PathStrokeType (2.0f));
            g.setColour (COL_SPECTRUM_DELTA);
            g.strokePath (medianPath (*timeline->vPairKirin, shift, chart, maximumHz), juce::PathStrokeType (1.2f));
        }
        else if (strips && ! paintVersionRangeStrips (g, content.toFloat(), timeline, stripViews.front(), gainDb, context))
        {
            g.setColour (COL_TEXT_SECONDARY);
            const auto message = versionAudible ? i18n::tr ("V AUDITION") : juce::String ("PLAY A WITH V ALIGNED");
            if (text_style::shownWidth (g.getCurrentFont(), message) <= content.getWidth())
                text_style::drawText (g, message, content, juce::Justification::centred);
        }
        return;
    }
    const auto frame = area.toFloat();  // V の画面は REF の主役の窓：塗った面の上に枠の内側の影を戻す
    // Give the identity its own line; the four band names need the full width.
    auto bands = primaryOnly ? juce::Rectangle<int>() : area.removeFromBottom (58);
    if (! primaryOnly) area.removeFromBottom (6);
    surface_material::paintPanel (g, area.toFloat(), 0.72f);
    window_material::paintInterior (g, frame, area.toFloat());
    auto header = area.removeFromTop (28).reduced (9, 1);
    g.setColour (COL_NORMAL.withAlpha (0.92f));
    g.setFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::visualization));
    const auto titleWidth = juce::roundToInt (std::ceil (text_style::shownWidth (g.getCurrentFont(), checkLabel))) + 12;
    text_style::drawEllipsized (g, checkLabel, header.removeFromLeft (juce::jmin (titleWidth, header.getWidth() * 2 / 5)),
                                juce::Justification::centredLeft);
    g.setFont (labelFont (context, typography::TextRole::legend, typography::Composition::visualization));
    g.setColour (COL_TEXT_TERTIARY);
    const auto legend = ready ? "SAME SECTION " + juce::String (juce::roundToInt (timeline->aPairKirin->frames / 10.0)) + " s"
                                    + (lowOnly ? juce::String (" / 20-250 Hz") : juce::String {})
                                    + (std::isfinite (gainDb) ? juce::String {} : juce::String (" / LEVEL NOT MATCHED"))
                              : versionAudible ? i18n::tr ("V AUDITION") : juce::String ("PLAY A WITH V ALIGNED");
    if (ready && versionPlays.isNotEmpty())
    {
        const auto abbreviated = i18n::tr ("V plays aligned to A");
        const auto full = i18n::tr ("V plays %1 aligned to A").replace ("%1", versionPlays);
        const auto font = displayTextFont (full, context, typography::TextRole::legend, typography::Composition::visualization);
        const auto legendWidth = juce::roundToInt (std::ceil (text_style::shownWidth (g.getCurrentFont(), legend)));
        const auto room = header.getWidth() - legendWidth - 96;
        const auto fits = [&] (const auto& line) { return font.getStringWidthFloat (line) + 10.0f <= room; };
        const auto shown = fits (full) ? full : fits (abbreviated) ? abbreviated : juce::String();
        if (shown.isNotEmpty())
        {
            juce::Graphics::ScopedSaveState save (g);
            g.setFont (minimumLabelFont (font, font.getHeight())); g.setColour (COL_NORMAL);
            const auto cell = header.removeFromRight (juce::roundToInt (std::ceil (font.getStringWidthFloat (shown))) + 10);
            text_style::drawText (g, shown, cell.toFloat(), juce::Justification::centredRight, false, text_style::LabelPolicy::fixed);
        }
    }
    text_style::drawEllipsized (g, legend, header, juce::Justification::centredRight);
    if (ready && (spectral || strips))  // 凡例の色（A は金の太い線、V は水色の細い線。図と同じ）
    {
        auto keys = header.withTrimmedRight (juce::roundToInt (std::ceil (text_style::shownWidth (g.getCurrentFont(), legend))) + 14);
        for (const auto& [name, colour, thickness] : { std::tuple { "V", COL_SPECTRUM_DELTA, 1.4f }, std::tuple { "A", COL_FLORA_BR, 2.8f } })
        {
            auto key = keys.removeFromRight (44);
            g.setColour (COL_TEXT_TERTIARY);
            text_style::drawEllipsized (g, name, key.removeFromRight (14), juce::Justification::centredLeft);
            g.setColour (colour);
            g.fillRect (key.removeFromRight (22).toFloat().withSizeKeepingCentre (18.0f, thickness));
        }
    }
    auto chart = area.toFloat().reduced (10.0f, 8.0f);
    if (ready && spectral) help::note (chart, help_text::versionSpectrum);
    if (ready && spectral) paintFrequencyTicks (g, chart, 20.0, maximumHz, context);  // どこが何 Hz か（2026-10-04）
    if (ready && spectral)
    {
        const auto contrasts = blauertVersus (timeline->aPairKirin->centersHz, timeline->aPairKirin->medianDb,
                                              timeline->vPairKirin->centersHz, timeline->vPairKirin->medianDb);
        paintBlauertZones (g, chart, 20.0, maximumHz, blauertSaid (chart, 'V', contrasts, 20.0, maximumHz, context));
        // 2026-10-04（A と V を両方読めるように）：A を太く下に、V を細く上に。同じ値でも両方見える。
        g.setColour (COL_FLORA_BR.withAlpha (0.9f));
        g.strokePath (medianPath (*timeline->aPairKirin, 0.0, chart, maximumHz), juce::PathStrokeType (2.8f));
        g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.95f));
        g.strokePath (medianPath (*timeline->vPairKirin, shift, chart, maximumHz), juce::PathStrokeType (1.4f));
        // The line runs on to the band just past the edge, drawn at the edge (see medianPath).
        const auto curve = [maximumHz] (const char* name, juce::Colour colour,
                                        const reference_audition::KirinSpectrumWindow& window, double gain)
        { return drawnCurve (name, colour, window.centersHz, window.medianDb, gain, 0.0, maximumHz * 1.12, maximumHz); };
        paintChartReading (g, chart, 20.0, maximumHz, pointer,
                           { curve ("A", COL_FLORA_BR, *timeline->aPairKirin, 0.0),
                             curve ("V", COL_SPECTRUM_DELTA, *timeline->vPairKirin, shift) },
                           [chart] (float level) { return dbY (level, chart); }, context);
        paintBlauertReadout (g, chart, 'V', contrasts, 20.0, maximumHz, context);
    }
    else
    {
        bool drew = false;
        if (strips)  // 2 つまでを横に並べる（C の画面と同じ）
        {
            auto cells = chart;
            const auto width = (cells.getWidth() - 12.0f * static_cast<float> (stripViews.size() - 1)) / static_cast<float> (stripViews.size());
            for (const auto& view : stripViews)
            {
                drew = paintVersionRangeStrips (g, cells.removeFromLeft (width), timeline, view, gainDb, context) || drew;
                cells.removeFromLeft (12.0f);
            }
        }
        if (! drew)
        {
            g.setColour (COL_TEXT_SECONDARY.withAlpha (0.92f));
            g.setFont (labelFont (context, typography::TextRole::status, typography::Composition::visualization));
            if (listening)
                text_style::drawLines (g, listeningGuide ('V'), chart.toNearestInt().reduced (24, 0), juce::Justification::centred, 3);
            else
                text_style::drawEllipsized (g, ! spectral && ! strips ? juce::String ("V compares spectrum and balance. This Check is shown on C.")
                                                : versionAudible ? i18n::tr ("V AUDITION")
                                                : juce::String ("V is measured over the same section as A while they are aligned"),
                                            chart.toNearestInt(), juce::Justification::centred);
        }
    }
    if (bands.isEmpty()) return;
    // 4 帯域の差を、見出し「VよりA（dB）」を主語に言葉で（「3.7少ない」。C の帯の行と同じ。良し悪しの色は付けない）。
    static constexpr const char* names[] { "LOW 20-250", "LOW-MID 250-2k", "MID 2k-8k", "HIGH 8k-20k" };
    help::note (bands, help_text::versionBands);
    const auto bandUnavailableReason = ! ready
        ? juce::String ("A and V measurement windows are not comparable.")
        : ! std::isfinite (gainDb) ? juce::String ("LEVEL NOT MATCHED") : juce::String {};
    g.setColour (COL_TEXT_TERTIARY);
    g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information));
    const auto heading = i18n::tr ("Band level difference  A - V (dB)");
    const auto headingRow = bands.removeFromTop (18).withTrimmedLeft (8);
    text_style::drawText (g, heading, headingRow.toFloat(), juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
    constexpr int gap = 6;
    const auto width = (bands.getWidth() - gap * 3) / 4;
    for (size_t band = 0; band < 4; ++band)
    {
        auto cell = bands.removeFromLeft (width);
        bands.removeFromLeft (gap);
        surface_material::paintPanel (g, cell.toFloat(), 0.6f);
        window_material::paintInterior (g, frame, cell.toFloat());
        auto inner = cell.reduced (4, 3);
        g.setColour (COL_TEXT_TERTIARY);
        g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information));
        text_style::drawEllipsized (g, names[band], inner.removeFromTop (inner.getHeight() / 2), juce::Justification::centredLeft);
        const auto a = ready ? timeline->aPairKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
        const auto v = ready ? timeline->vPairKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
        const bool shown = std::isfinite (v) && a > -200.0 && std::isfinite (gainDb);
        const auto difference = shown ? a - (v + shift) : std::numeric_limits<double>::quiet_NaN();
        if (std::isfinite (difference))
        {
            g.setColour (COL_OBSERVATORY_VALUE);
            g.setFont (monoFont (context, typography::TextRole::readout, typography::Composition::information));
            const auto digits = hypha::display_number::fixedAscii (difference, 1);
            const auto value = (difference >= 0.05 ? juce::String ("+") : juce::String())
                + (digits == "-0.0" ? juce::String ("0.0") : digits);
            text_style::drawText (g, value, inner.toFloat(), juce::Justification::centredLeft, false, text_style::LabelPolicy::fixed);
        }
        else
        {
            help::note (cell, bandUnavailableReason);
            g.setColour (COL_MUTED);
            g.setFont (monoFont (context, typography::TextRole::readout, typography::Composition::information));
            text_style::drawEllipsized (g, juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")), inner, juce::Justification::centredLeft);
        }
    }
}
}
