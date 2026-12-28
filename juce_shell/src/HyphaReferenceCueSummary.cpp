#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceSpectrumDisplay.h"
#include "HyphaCurveRuns.h"
#include "HyphaCueTimelineRows.h"
#include "HyphaDisplayNumber.h"
#include "HyphaReferenceChartReading.h"

#include "HyphaReferenceAComparison.h"
#include "HyphaReferenceAWindowControl.h"
#include "HyphaReferenceBlauertZones.h"
#include "HyphaReferenceLegend.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "reference_audition/ReferenceASong.h"
#include "reference_audition/ReferenceBlauertBands.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hypha::reference_ui
{
namespace
{
// HyphaReferenceVisuals と同じ縦軸（スペクトルの dBFS）。
constexpr double minimumDb = -120.0, maximumDb = 6.0;
constexpr int minimumAFrames = 30;  // A の窓が 3 秒に満たないあいだは比べない（短い窓は揺れる）

float dbY (double db, juce::Rectangle<float> area)
{
    return area.getBottom() - static_cast<float> ((juce::jlimit (minimumDb, maximumDb, db) - minimumDb) / (maximumDb - minimumDb))
        * area.getHeight();
}

float logX (double hz, double minimumHz, double maximumHz, juce::Rectangle<float> area)
{
    const auto normalized = std::log (juce::jlimit (minimumHz, maximumHz, hz) / minimumHz) / std::log (maximumHz / minimumHz);
    return area.getX() + static_cast<float> (normalized) * area.getWidth();
}

}

bool aSpectrumReady (const State& state) noexcept
{
    const auto& a = state.aKirin;
    return a && a->frames >= minimumAFrames && a->centersHz.size() >= 2
        && a->medianDb.size() == a->centersHz.size()
        && reference_audition::blauertBandsAligned (a->centersHz, a->centersHz)
        && std::all_of (a->medianDb.begin(), a->medianDb.end(), [] (float v) { return std::isfinite (v); });
}

bool cueComparisonWindowReady (const State& state) noexcept
{
    return kirinComparable (state) && state.aKirin->frames >= minimumAFrames;
}

static bool heardComparison (const State& state) noexcept
{
    return state.bSelected && state.audibleHeard && state.audibleComparisonSlot == state.comparisonSlot;
}

double comparisonGainDb (const State& state) noexcept
{
    if (state.comparisonMode == "original") return 0.0;
    if (heardComparison (state)) return state.appliedGainDb;
    const auto source = state.followA ? state.wholeSongLoudness : state.cueLoudness;  // FOLLOW A は曲全体で合わせる
    return state.comparisonMode == "loudness_match" ? state.aWindowLoudness - (source + state.cueLoudnessOffsetLu)
                                                    : std::numeric_limits<double>::quiet_NaN();
}

double chartGainDb (const State& state) noexcept
{
    if (! state.song.shown) return comparisonGainDb (state);
    if (state.comparisonMode == "original") return 0.0;
    return state.comparisonMode == "loudness_match"
        ? state.song.aLoudness - (state.song.cLoudness + state.cueLoudnessOffsetLu) : std::numeric_limits<double>::quiet_NaN();
}

void applySongComparison (State& state, const reference_audition::ASongSummary* a,
                          std::shared_ptr<const reference_audition::KirinSpectrumWindow> c, double cLoudness)
{
    auto& song = state.song;
    song = { song.chosen };
    if (! song.chosen || state.comparisonSlot != 2 || ! songSupported (state)) return;
    if (! c) { song.cMissing = true; return; }
    song.shown = true;
    song.cLoudness = cLoudness;
    if (a != nullptr) { song.aSlots = a->slots; song.aBeyond = a->beyondLimit; song.aLoudness = a->loudness; }
    state.aKirin = a != nullptr ? a->spectrum : nullptr;
    state.cueKirin = std::move (c);
    state.cueSubstitute = CueSubstitute::none;  // 曲全体の範囲で比べている（Cue の値の代わりではない）
}

juce::String songALegend (int slots)
{
    return "FROM START " + referenceCueClock (slots / 10.0);
}

bool kirinComparable (const State& state) noexcept
{
    if (! state.aKirin || ! state.cueKirin || limitedReference (state.sourceSampleRateHz)) return false;
    const auto& a = *state.aKirin;
    const auto& c = *state.cueKirin;
    const auto count = a.centersHz.size();
    if (count == 0 || c.centersHz.size() != count || a.medianDb.size() != count || c.medianDb.size() != count)
        return false;
    return a.centersHz == c.centersHz && reference_audition::blauertBandsAligned (a.centersHz, c.centersHz)
        && std::all_of (a.medianDb.begin(), a.medianDb.end(), [] (float v) { return std::isfinite (v); })
        && std::all_of (c.medianDb.begin(), c.medianDb.end(), [] (float v) { return std::isfinite (v); });
}

bool paintCueSpectrum (juce::Graphics& g, juce::Rectangle<float> area, const State& state, double minimumHz, double maximumHz,
                       presentation::Context context)
{
    if (! state.separateComparisons || state.comparisonSlot != 2) return false;
    const bool aReady = aSpectrumReady (state);
    const auto limit = std::min (maximumHz, referenceUpperHz (state.sourceSampleRateHz));
    const reference_audition::KirinSpectrumWindow empty;
    const auto& cue = state.cueKirin ? *state.cueKirin : empty;
    const auto count = cue.centersHz.size();
    if (cue.medianDb.size() != count || cue.p10Db.size() != count || cue.p90Db.size() != count
        || (count != 0 && ! reference_audition::blauertBandsAligned (cue.centersHz, cue.centersHz))) return false;
    for (size_t index = 0; index < count; ++index)
        if (! std::isfinite (cue.p10Db[index]) || ! std::isfinite (cue.medianDb[index]) || ! std::isfinite (cue.p90Db[index])
            || cue.p10Db[index] > cue.medianDb[index] || cue.medianDb[index] > cue.p90Db[index]) return false;
    help::note (area, state.song.shown ? help_text::songSpectrum : help_text::cueSpectrum);
    const auto gain = chartGainDb (state);
    const bool matched = std::isfinite (gain);
    const auto shift = matched ? gain : 0.0;
    juce::Path band;
    curve_runs::Trace median;
    std::vector<juce::Point<float>> upper, lower;
    bool started = false;
    // 目標の範囲（Cue の p10〜p90）。線より先に薄く敷く。
    for (size_t index = 0; index < cue.centersHz.size(); ++index)
    {
        const auto hz = cue.centersHz[index];
        if (hz < minimumHz || hz > limit) continue;
        const auto x = logX (hz, minimumHz, maximumHz, area);
        const juce::Point<float> top { x, dbY (cue.p90Db[index] + shift, area) };
        const juce::Point<float> mid { x, dbY (cue.medianDb[index] + shift, area) };
        lower.push_back ({ x, dbY (cue.p10Db[index] + shift, area) });
        upper.push_back (top);
        median.add (mid);
        started = true;
    }
    if (! started && ! aReady) return false;
    const auto contrasts = cueComparisonWindowReady (state)
        ? blauertVersus (state.aKirin->centersHz, state.aKirin->medianDb, cue.centersHz, cue.medianDb) : AVersus {};
    paintBlauertZones (g, area, minimumHz, maximumHz, blauertSaid (area, 'C', contrasts, minimumHz, maximumHz, context));
    curve_runs::addBand (band, upper, lower);
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.14f));
    g.fillPath (band);
    // A を太く下に、C を細く上に（同じ値でも両方見える。2026-10-04）。
    if (aReady)
    {
        curve_runs::Trace live;
        for (size_t index = 0; index < state.aKirin->centersHz.size(); ++index)
        {
            const auto hz = state.aKirin->centersHz[index];
            if (hz < minimumHz || hz > maximumHz) continue;
            const juce::Point<float> point { logX (hz, minimumHz, maximumHz, area), dbY (state.aKirin->medianDb[index], area) };
            live.add (point);
        }
        g.setColour (COL_FLORA_BR.withAlpha (0.9f));
        g.strokePath (live.path(), juce::PathStrokeType (2.8f));
    }
    g.setColour (COL_SPECTRUM_DELTA.withAlpha (0.95f));
    g.strokePath (median.path(), juce::PathStrokeType (1.4f));
    std::vector<ReadCurve> curves;
    if (aReady)
        curves.push_back (drawnCurve ("A", COL_FLORA_BR, state.aKirin->centersHz, state.aKirin->medianDb,
                                      0.0, minimumHz, maximumHz));
    curves.push_back (drawnCurve ("C", COL_SPECTRUM_DELTA, cue.centersHz, cue.medianDb, shift,
                                  minimumHz, limit));
    const ReadRange range { drawnCurve ("", COL_NORMAL, cue.centersHz, cue.p10Db, shift, minimumHz, limit),
                            drawnCurve ("", COL_NORMAL, cue.centersHz, cue.p90Db, shift, minimumHz, limit),
                            blauertShown (minimumHz, maximumHz) ? blauertReadoutHeight : 0.0f };
    paintChartReading (g, area, minimumHz, maximumHz, state.chartPointer, curves,
                       [area] (float level) { return dbY (level, area); }, context, &range);
    if (aReady)  // 曲の中の帯どうしの差なので、音量を合わせていなくても出せる
        paintBlauertReadout (g, area, 'C', contrasts, minimumHz, maximumHz, context);
    return true;
}

juce::String aWindowLegend (int frames)
{
    const auto seconds = juce::roundToInt (frames / 10.0);
    return seconds < 60 ? "A LAST " + juce::String (seconds) + " s" : "A LAST " + referenceCueClock (seconds);
}

juce::String cueSpectrumLegend (const State& state, bool targetRange)
{
    const bool aReady = aSpectrumReady (state);
    const auto a = ! aReady ? juce::String ("A NOT MEASURED")
        : state.song.shown ? songALegend (state.song.aSlots) : aWindowLegend (state.aKirin->frames);
    if (! state.cueKirin && aReady) return a + " / A only. Choose a 48 kHz song to compare";
    juce::String detail;
    if (const auto limit = referenceLimitLegend (state.sourceSampleRateHz); limit.isNotEmpty()) detail = " / " + limit;
    if (aReady && state.cueKirin && ! kirinComparable (state))
    {
        const auto upper = referenceUpperHz (state.sourceSampleRateHz);
        const auto difference = commonBandReading (*state.aKirin, state.cueKirin->centersHz, state.cueKirin->medianDb,
                                                   chartGainDb (state), 'C', upper);
        if (difference.isNotEmpty()) detail += " / " + difference;
    }
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto duration = state.sourceDurationSeconds;
    const auto measuredPart = state.cueSubstitute == CueSubstitute::wholeSong
        ? reference_audition::CuePart::whole : state.cuePart;
    const auto c = ! state.song.shown ? cuePartLegend ("C", measuredPart, nan, nan, false)
        : std::isfinite (duration) && duration > 0.0 ? "C SONG 0:00-" + referenceCueClock (duration) : juce::String ("C SONG");
    return a + " / " + c + detail + (targetRange ? juce::String (" / ") + targetRangeLegend : juce::String())
        + (std::isfinite (chartGainDb (state)) ? "" : " / LEVEL NOT MATCHED");
}

juce::String cueChartLegend (juce::Rectangle<float> chart, const juce::String& heading, const State& state, presentation::Context context)
{
    constexpr float minimumPlot = 40.0f;
    const auto legend = cueSpectrumLegend (state);
    const auto header = referenceHeaderLayout (chart, heading, legend, context, AWindowControl::arrowWidth);
    return chart.getHeight() - header.height >= minimumPlot ? legend : cueSpectrumLegend (state, false);
}

juce::String matchReadout (const State& state)
{
    if (state.comparisonMode == "original") return "ORIGINAL LEVEL";
    const auto gain = comparisonGainDb (state);
    if (! std::isfinite (gain)) return {};
    const auto value = "C " + gainText (displayGainDb (state, gain)) + " dB";
    // 合わせ方（MATCHED AND FIXED）は状態の行が言い、鳴っていることは色で分かる。2 度言うと読みが切れた（「MATCHED / C
    // −4.9 dB /…」2026-10-04、「MATCH済み / C −1.2…」2026-10-05）。鳴っていなければ鳴らすときの gain。
    return state.comparisonSlot == 2 && heardComparison (state) ? value : "ON PLAY: " + value;
}

namespace
{
// 2026-10-04：1 段（図を大きくする）。左に見出し（CよりA（dB））を 1 度だけ、4 帯域は名前と差を 1 行に。
// 差は見出しの A を主語に言葉で（「3.7少ない」。HyphaReferenceAComparison.h）。
constexpr const char* bandNames[] { "LOW 20-250", "LOW-MID 250-2k", "MID 2k-8k", "HIGH 8k-20k" };
constexpr const char* bandHeading = "A - C (dB)";
constexpr int bandGap = 6, bandPadding = 8, bandNameGap = 6;

struct BandLayout
{
    int heading = 0;
    std::array<int, 4> cells {};
    bool fits = false;
};

// 欄の幅は名前と大きな差の文（24.5）の幅に余白を足し、残りを等分する（値が変わっても欄は動かない）。
// 足りなければ等分にして名前を省略する（差の文は省略しない）。
BandLayout bandLayout (int width, const presentation::Context& context)
{
    BandLayout layout;
    const auto words = labelFont (context, typography::TextRole::unit, typography::Composition::information);
    layout.heading = juce::roundToInt (std::ceil (text_style::shownWidth (words, bandHeading))) + 10;
    const auto reserve = std::ceil (std::max (aComparisonWidth (compareBand ({ 0.0, 24.5 }), context), aComparisonWidth (compareBand ({ 24.5, 0.0 }), context)));
    const auto available = width - layout.heading - bandGap * 3;
    std::array<int, 4> need {};
    int total = 0;
    for (size_t band = 0; band < need.size(); ++band)
    {
        need[band] = juce::roundToInt (std::ceil (text_style::shownWidth (words, bandNames[band]) + bandNameGap + reserve)) + bandPadding * 2;
        total += need[band];
    }
    layout.fits = total <= available;
    for (size_t band = 0; band < need.size(); ++band)
        layout.cells[band] = layout.fits ? need[band] + (available - total) / 4 : available / 4;
    return layout;
}
}

bool bandSummaryFits (int width, const presentation::Context& context)
{
    return bandLayout (width, context).fits;
}

void paintBandSummary (juce::Graphics& g, juce::Rectangle<int> area, const State& state, presentation::Context context)
{
    const auto gain = chartGainDb (state);
    const bool ready = cueComparisonWindowReady (state) && std::isfinite (gain);
    // The legend already reads a shared-band difference (" Hz  "); do not also call the two not comparable.
    const bool shared = aSpectrumReady (state) && state.cueKirin && ! kirinComparable (state)
        && commonBandReading (*state.aKirin, state.cueKirin->centersHz, state.cueKirin->medianDb, gain, 'C',
                              referenceUpperHz (state.sourceSampleRateHz)).contains (" Hz  ");
    const auto localReason = ! cueComparisonWindowReady (state)
        ? juce::String (shared ? "" : state.aKirin && state.aKirin->frames >= minimumAFrames
                            ? "A and C not comparable. Choose another C song" : "A and C not comparable yet. Keep playing A")
        : ! std::isfinite (gain) ? juce::String ("LEVEL NOT MATCHED") : juce::String {};
    help::note (area, state.song.shown ? help_text::songBands : help_text::cueBands);
    if (context.referenceCheck && area.getWidth() < 640)
    {
        static constexpr const char* names[] { "LOW", "L-M", "MID", "HI" };
        const auto font = labelFont (context, typography::TextRole::unit, typography::Composition::information);
        g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information)); g.setColour (COL_NORMAL);
        const auto headingWidth = juce::roundToInt (std::ceil (text_style::shownWidth (font, bandHeading))) + 4;
        text_style::drawEllipsized (g, bandHeading, area.removeFromLeft (headingWidth), juce::Justification::centredLeft);
        for (size_t band = 0; band < 4; ++band)
        {
            const auto cell = area.removeFromLeft (area.getWidth() / static_cast<int> (4 - band));
            const auto a = ready ? state.aKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
            const auto c = ready ? state.cueKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
            const auto delta = reference_audition::hasCheckBalanceLevel (a) && reference_audition::hasCheckBalanceLevel (c)
                ? a - c - gain : std::numeric_limits<double>::quiet_NaN();
            const auto value = std::abs (delta) < 0.05 ? 0.0 : delta;
            const auto number = std::isfinite (value) ? (value > 0.0 ? "+" : "") + display_number::withMinus (hypha::display_number::fixedAscii (value, 1))
                : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"));
            if (! std::isfinite (value)) help::note (cell, localReason);
            text_style::drawEllipsized (g, juce::String (names[band]) + " " + number, cell, juce::Justification::centred);
        }
        return;
    }
    const auto layout = bandLayout (area.getWidth(), context);
    g.setColour (context.referenceCheck ? COL_NORMAL : COL_TEXT_TERTIARY);
    g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information));
    text_style::drawEllipsized (g, bandHeading, area.removeFromLeft (layout.heading), juce::Justification::centredLeft);
    for (size_t band = 0; band < layout.cells.size(); ++band)
    {
        auto cell = area.removeFromLeft (layout.cells[band]);
        area.removeFromLeft (bandGap);
        surface_material::paintPanel (g, cell.toFloat(), 0.6f);
        auto inner = cell.reduced (bandPadding, 0);
        const auto c = ready ? state.cueKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
        const auto a = ready ? state.aKirin->balanceDb[band] : std::numeric_limits<double>::quiet_NaN();
        const auto comparison = reference_audition::hasCheckBalanceLevel (a) && reference_audition::hasCheckBalanceLevel (c)
            ? compareBand ({ a, c + gain }) : AComparison {};
        const auto phraseWidth = comparison.shown() ? std::ceil (aComparisonWidth (comparison, context)) : 16.0f;
        auto phrase = inner.removeFromRight (std::min (inner.getWidth(), juce::roundToInt (phraseWidth)));
        g.setColour (context.referenceCheck ? COL_NORMAL : COL_TEXT_TERTIARY);
        g.setFont (labelFont (context, typography::TextRole::unit, typography::Composition::information));
        text_style::drawEllipsized (g, bandNames[band], inner.withTrimmedRight (bandNameGap), juce::Justification::centredLeft);
        if (comparison.shown())
            paintAComparison (g, comparison, phrase.toFloat(), juce::Justification::centredRight, context, context.referenceCheck ? COL_NORMAL : COL_TEXT_SECONDARY,
                              COL_OBSERVATORY_VALUE);
        else
        {
            help::note (cell, localReason);
            g.setColour (COL_MUTED);
            g.setFont (monoFont (context, typography::TextRole::readout, typography::Composition::information));
            text_style::drawEllipsized (g, juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")), phrase, juce::Justification::centredRight);
        }
    }
}

// FOLLOW A では C は曲全体を A の位置で鳴らす：Cue の箱を描かず曲全体を帯にし、札は「FOLLOW A（+ずらし） / 長さ」。
// SONG では比べている曲全体を Cue の箱と同じ金の地と枠で示し、鳴っている所（LOOP の Cue・FOLLOW A の位置）はその上に。
void paintCueBar (juce::Graphics& g, juce::Rectangle<int> area, const State& state, presentation::Context context)
{
    const bool follow = state.followA, song = state.song.shown;
    help::note (area, follow ? help_text::cueBarFollow : song ? help_text::cueBarSong : help_text::cueBar);
    surface_material::paintPanel (g, area.toFloat(), 0.6f);
    const auto duration = state.sourceDurationSeconds;
    if (! std::isfinite (duration) || duration <= 0.0) return;
    const bool exactCue = std::isfinite (state.cueStartSeconds) && std::isfinite (state.cueEndSeconds)
        && state.cueStartSeconds >= 0.0 && state.cueEndSeconds > state.cueStartSeconds && state.cueEndSeconds <= duration;
    if (! follow && ! song && ! exactCue) return;
    const auto labelFont = monoFont (context, typography::TextRole::unit, typography::Composition::information);
    const auto rows = cueTimelineRows (area.getHeight(), juce::roundToInt (labelFont.getHeight()) + 2);
    auto labelArea = area.removeFromTop (rows.labelHeight);
    auto track = area.reduced (8, 1).toFloat();
    if (track.isEmpty()) return;
    const auto x = [&track, duration] (double seconds)
    { return track.getX() + static_cast<float> (juce::jlimit (0.0, 1.0, seconds / duration)) * track.getWidth(); };
    g.setColour (COL_MUTED.withAlpha (0.16f));
    // Ten-second divisions remain the base grid. Coarsen by whole divisions
    // when a long take would otherwise redraw many ticks at the same pixel.
    const auto visibleTicks = juce::jlimit (1, 80, static_cast<int> (track.getWidth() / 8.0f));
    const auto tickStep = 10.0 * std::max (1.0, std::ceil (duration / (10.0 * visibleTicks)));
    for (int i = 1; i <= visibleTicks && i * tickStep < duration; ++i)
        g.drawVerticalLine (juce::roundToInt (x (i * tickStep)), track.getY() + track.getHeight() * 0.55f, track.getBottom());
    if (song)
    {
        g.setColour (COL_FLORA.withAlpha (0.16f));
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (COL_FLORA_BR.withAlpha (0.8f));
        g.drawRoundedRectangle (track, 2.0f, 1.0f);
    }
    if ((follow && ! song) || (! follow && exactCue))
    {
        // SONG の中で確かめられた Cue だけを、一段濃く描く。
        const auto cue = follow ? track : juce::Rectangle<float>::leftTopRightBottom (
            x (state.cueStartSeconds), track.getY(),
            std::min (track.getRight(), std::max (x (state.cueEndSeconds), x (state.cueStartSeconds) + 2.0f)), track.getBottom());
        const auto playing = song ? cue.reduced (0.0f, 3.0f) : cue;
        g.setColour (COL_FLORA.withAlpha (song ? 0.42f : follow ? 0.08f : 0.16f));
        g.fillRoundedRectangle (playing, 2.0f);
        g.setColour (COL_FLORA_BR.withAlpha (follow ? 0.4f : 0.8f));
        g.drawRoundedRectangle (playing, 2.0f, 1.0f);
    }
    if (std::isfinite (state.cuePlayheadSeconds) && state.cuePlayheadSeconds >= 0.0 && state.cuePlayheadSeconds <= duration)
    {
        g.setColour (COL_SPECTRUM_DELTA_BR);
        g.fillRect (juce::Rectangle<float> (x (state.cuePlayheadSeconds) - 0.75f, track.getY(), 1.5f, track.getHeight()));
    }
    g.setFont (monoFont (context, typography::TextRole::unit, typography::Composition::information));
    g.setColour (song ? COL_FLORA_BR : COL_TEXT_TERTIARY);
    auto labels = labelArea.reduced (12, 0);
    text_style::drawEllipsized (g, "0:00", labels.removeFromLeft (40), juce::Justification::centredLeft);
    g.setColour (COL_FLORA_BR);
    const auto offset = std::abs (state.followOffsetSeconds) < 0.005 ? juce::String() : " " + followOffsetText (state.followOffsetSeconds);
    text_style::drawEllipsized (g, (follow ? "FOLLOW A" + offset
                                           : ! exactCue ? juce::String ("SONG")
                                           : "CUE " + referenceCueClock (state.cueStartSeconds) + "-" + referenceCueClock (state.cueEndSeconds)
                                                 + (state.cueLoops ? " / LOOP" : "")) + " / " + referenceCueClock (duration),
                                labels, juce::Justification::centredRight);
}
}
