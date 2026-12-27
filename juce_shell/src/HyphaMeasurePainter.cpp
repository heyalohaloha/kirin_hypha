#include "HyphaDisplayNumber.h"
#include "HyphaCurveRuns.h"
#include "HyphaMeasurePainter.h"
#include "HyphaTextStyle.h"
#include "HyphaKeptArt.h"
#include "HyphaStopReasonWrap.h"
#include "HyphaBalancedReason.h"
#include "measure/SoundHero.h"
#include <algorithm>
#include <cmath>
namespace hypha::measure_face
{
namespace
{
using typography::TextRole;
void drawLabel (juce::Graphics& g, const presentation::Context& context, TextRole role,
                const juce::String& text, juce::Rectangle<int> bounds,
                juce::Justification justification, int lines = 1)
{
    g.setFont (labelFont (context, role, typography::Composition::visualization));
    text_style::drawLines (g, text, bounds, justification, lines);
}
juce::String pairedLegend (const char* slot, const std::uint8_t* label, std::uint32_t length)
{
    if (length == 0 || length > KIRIN_MEASURE_AB_LABEL_BYTES) return juce::String (slot);
    const auto name = juce::String::fromUTF8 (reinterpret_cast<const char*> (label), int (length)).trim();
    return name.isEmpty() ? juce::String (slot) : juce::String (slot) + "  " + name;
}
void drawPairedLegend (juce::Graphics& g, const presentation::Context& context,
                       const juce::String& text, juce::Rectangle<int> bounds, juce::Justification justification)
{
    g.setFont (labelFont (context, TextRole::legend, typography::Composition::visualization));
    text_style::drawEllipsizedKeepingVersion (g, text, bounds, justification, text_style::LabelPolicy::fixed);
}

void paintHarmonics (juce::Graphics& g, juce::Rectangle<int> panel,
                     const presentation::Context& context, const KirinMeasureHarmonicSeries& a,
                     const KirinMeasureHarmonicSeries* b, const KirinMeasureAbView* labels = nullptr)
{
    auto room = panel.reduced (5, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    const auto rowHeight = static_cast<int> (std::ceil (labelFont (
        context, TextRole::readout, typography::Composition::visualization).getHeight()));
    const auto requiredRows = rowHeight * KIRIN_MEASURE_HARMONIC_ORDERS;
    if (room.getHeight() < 30 + requiredRows)
    {
        drawLabel (g, context, TextRole::status, "Enlarge the window to see harmonics",
                   room, juce::Justification::centred, 2);
        return;
    }
    drawLabel (g, context, TextRole::legend, b ? "HARMONICS  A / B" : "HARMONICS",
               room.removeFromTop (17), juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::unit, "dBc", room.removeFromTop (13), juce::Justification::centredRight);
    if (b != nullptr && labels != nullptr && room.getHeight() >= 18 + requiredRows)
    {
        auto names = room.removeFromTop (18);
        names.removeFromLeft (21);
        auto left = names.removeFromLeft (names.getWidth() / 2);
        g.setColour (juce::Colour { 0xffe0bd7e });
        drawPairedLegend (g, context, pairedLegend ("A", labels->a_label, labels->a_label_len),
                   left.reduced (2, 0), juce::Justification::centredRight);
        g.setColour (juce::Colour { 0xff8a94a6 });
        drawPairedLegend (g, context, pairedLegend ("B", labels->b_label, labels->b_label_len),
                   names.reduced (2, 0), juce::Justification::centredRight);
    }
    const auto height = room.getHeight() / KIRIN_MEASURE_HARMONIC_ORDERS;
    const auto value = [] (const KirinMeasureHarmonicSeries& series, int index) {
        if ((series.measured_mask & (1u << index)) != 0 && std::isfinite (series.dbc[index]))
            return hypha::display_number::fixedAscii (series.dbc[index], 1);
        return juce::String::fromUTF8 (u8"—");
    };
    for (int index = 0; index < KIRIN_MEASURE_HARMONIC_ORDERS; ++index)
    {
        auto row = room.removeFromTop (height);
        g.setColour (juce::Colour { 0xffb9b3aa });
        drawLabel (g, context, TextRole::legend, "H" + juce::String (index + 2), row.removeFromLeft (21),
                   juce::Justification::centredLeft);
        if (b != nullptr)
        {
            g.setColour (juce::Colour { 0xff8a94a6 });
            drawLabel (g, context, TextRole::readout, value (*b, index), row.removeFromRight (row.getWidth() / 2),
                       juce::Justification::centredRight);
        }
        g.setColour (juce::Colour { 0xffe0bd7e });
        drawLabel (g, context, TextRole::readout, value (a, index), row, juce::Justification::centredRight);
    }
}
void paintEmptySignal (juce::Graphics& g, juce::Rectangle<int> panel,
                       const presentation::Context& context, bool showEmptyHarmonics, bool resultCanBeSaved)
{
    const auto* empty = resultCanBeSaved ? "RESULT NOT DISPLAYED" : "NO RESULT";
    auto room = panel.reduced (8, 4);
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (room.getWidth() < 195 || room.getHeight() < 85)
    {
        drawLabel (g, context, TextRole::status, empty, room, juce::Justification::centred, 2);
        return;
    }
    if (showEmptyHarmonics)
    {
        auto harmonics = room.removeFromRight (juce::jmin (130, room.getWidth() / 3)).reduced (4, 0);
        drawLabel (g, context, TextRole::legend, juce::String::fromUTF8 (u8"HARMONICS · dBc"), harmonics.removeFromTop (18),
                   juce::Justification::centredLeft);
        const auto harmonicHeight = harmonics.getHeight() / 8;
        for (int order = 2; order <= 9; ++order)
        {
            auto row = harmonics.removeFromTop (harmonicHeight);
            const auto value = row.removeFromRight (14);
            drawLabel (g, context, TextRole::legend, juce::String ("H") + juce::String (order), row,
                   juce::Justification::centredLeft);
            drawLabel (g, context, TextRole::readout, juce::String::fromUTF8 (u8"—"), value, juce::Justification::centred);
        }
    }
    auto headers = room.removeFromTop (18).reduced (4, 0);
    auto difference = headers.removeFromRight (42);
    drawLabel (g, context, TextRole::legend, "RESPONSE", headers, juce::Justification::centredLeft);
    drawLabel (g, context, TextRole::axis, juce::String::fromUTF8 (u8"Δ dB"), difference,
               juce::Justification::centredRight);
    drawLabel (g, context, TextRole::axis, "Hz", room.removeFromBottom (14), juce::Justification::centred);
    const auto plot = room.reduced (4, 2);
    g.setColour (juce::Colour { 0xff6f6860 });
    g.drawRect (plot.toFloat());
    g.setColour (juce::Colour { 0xffd6d0c6 });
    drawLabel (g, context, TextRole::status, empty, plot, juce::Justification::centred, 2);
}
const char* abReason (std::uint8_t status)
{
    switch (status)
    {
        case KIRIN_MEASURE_AB_MISSING_A: return "Pin a completed measurement to A";
        case KIRIN_MEASURE_AB_MISSING_B: return "Pin a completed measurement to B";
        case KIRIN_MEASURE_AB_DIFFERENT_PLAN: return "Test plans differ. Use one plan for A and B";
        case KIRIN_MEASURE_AB_NO_CURVE: return "No RESPONSE curves. Pin RESPONSE results";
        case KIRIN_MEASURE_AB_TOO_MANY_POINTS: return "RESPONSE curves exceed the display limit";
        default: return "No RESPONSE curves. Pin RESPONSE results";
    }
}
void paintResponse (juce::Graphics& g, juce::Rectangle<int> panel,
                    const presentation::Context& context, const KirinMeasureAbView& frame,
                    std::uint8_t status, bool compare)
{
    auto room = panel.reduced (8, 4);
    if (compare && status != KIRIN_MEASURE_AB_READY)
    {
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::status, abReason (status), room,
                   juce::Justification::centred, 2);
        return;
    }
    const auto aCount = compare ? frame.a_count : frame.current_count;
    const auto bCount = compare ? frame.b_count : 0;
    if (aCount == 0 || aCount > KIRIN_MEASURE_AB_POINTS || bCount > KIRIN_MEASURE_AB_POINTS || (compare && bCount == 0))
        return;
    const auto* a = compare ? frame.a : frame.current;
    const auto* b = frame.b;
    auto legend = room.removeFromTop (19);
    auto xAxis = room.removeFromBottom (16);
    auto yAxis = room.removeFromLeft (45);
    const auto plot = room.reduced (1, 1).toFloat();
    g.setColour (juce::Colour { 0xffd6d0c6 });
    if (plot.getWidth() < 40 || plot.getHeight() < 28)
        return drawLabel (g, context, TextRole::status, "Enlarge the window to see the response graph", panel.reduced (8, 4), juce::Justification::centred, 2);
    auto minHz = a[0].hz, maxHz = a[0].hz, minDb = 0., maxDb = 0.;
    const auto range = [&] (const KirinMeasureAbPoint* p, std::uint32_t count)
    {
        for (std::uint32_t i = 0; i < count; ++i)
        {
            if (! std::isfinite (p[i].hz) || ! std::isfinite (p[i].db) || p[i].hz <= 0.0)
                return false;
            minHz = std::min (minHz, p[i].hz); maxHz = std::max (maxHz, p[i].hz);
            minDb = std::min (minDb, p[i].db); maxDb = std::max (maxDb, p[i].db);
        }
        return true;
    };
    if (! range (a, aCount) || ! range (b, bCount)) return;
    minDb = std::floor (minDb / 6.) * 6. - 6.;
    maxDb = std::ceil (maxDb / 6.) * 6. + 6.;
    const auto dbSpan = maxDb - minDb;
    if (!std::isfinite (dbSpan) || dbSpan <= 0.0)
    {
        // Finite input values alone do not guarantee a representable axis.
        g.setColour (juce::Colour { 0xffd6d0c6 });
        drawLabel (g, context, TextRole::status, "Response out of range. Measure again", room,
                   juce::Justification::centred, 2);
        return;
    }
    const auto logLow = std::log (minHz), logHigh = std::log (maxHz);
    const auto point = [&] (const KirinMeasureAbPoint& p) -> juce::Point<float>
    {
        const auto normalizedX = logHigh > logLow ? (std::log (p.hz) - logLow) / (logHigh - logLow) : 0.5;
        return { plot.getX() + float (normalizedX * plot.getWidth()),
                 plot.getY() + float ((maxDb - p.db) / dbSpan * plot.getHeight()) };
    };
    const auto gold = juce::Colour { 0xffe0bd7e };  const auto blue = juce::Colour { 0xff8a94a6 };
    g.setColour (juce::Colour { 0xff6f6860 });  g.drawRect (plot);
    const auto zeroY = juce::roundToInt (point ({ minHz, 0., 0 }).y);
    g.drawHorizontalLine (zeroY, plot.getX(), plot.getRight());
    g.setColour (juce::Colour { 0xffb9b3aa });
    const auto levelName = [] (double db) { return hypha::display_number::fixedAscii (db, 0) + " dB"; };
    const auto frequencyName = [] (double hz) {
        return hz >= 1000.0 ? hypha::display_number::fixedAscii (hz / 1000.0, hz >= 10'000.0 ? 1 : 2) + " kHz"
                            : hypha::display_number::fixedAscii (hz, hz < 100.0 ? 1 : 0) + " Hz";
    };
    const auto upper = yAxis.removeFromTop (16), lower = yAxis.removeFromBottom (16);
    drawLabel (g, context, TextRole::axis, levelName (maxDb), upper, juce::Justification::centredRight);
    drawLabel (g, context, TextRole::axis, levelName (minDb), lower, juce::Justification::centredRight);
    if (zeroY >= yAxis.getY() + 8 && zeroY <= yAxis.getBottom() - 8)
        drawLabel (g, context, TextRole::axis, "0 dB", yAxis.withY (zeroY - 8).withHeight (16),
                   juce::Justification::centredRight);
    xAxis.removeFromLeft (45);
    if (maxHz > minHz && xAxis.getWidth() >= 124)
    {
        auto left = xAxis.removeFromLeft (xAxis.getWidth() / 2);
        drawLabel (g, context, TextRole::axis, frequencyName (minHz), left, juce::Justification::centredLeft);
        drawLabel (g, context, TextRole::axis, frequencyName (maxHz), xAxis, juce::Justification::centredRight);
    }
    else
        drawLabel (g, context, TextRole::axis, maxHz > minHz ? juce::String ("Hz") : frequencyName (minHz),
                   xAxis, juce::Justification::centred);
    {
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (room);
        const auto curve = [&] (const KirinMeasureAbPoint* p, std::uint32_t count,
                                juce::Colour color, float weight)
        {
            g.setColour (color);  curve_runs::Trace trace;
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto here = point (p[i]);
                if (i == 0 || p[i].join_previous != 1)
                {
                    trace.gap();
                    const auto radius = juce::jmax (1.5f, weight * 0.7f);
                    g.fillEllipse (here.x - radius, here.y - radius, 2.0f * radius, 2.0f * radius);
                }
                trace.add (here);
            }
            g.strokePath (trace.path(), juce::PathStrokeType (weight));
        };
        // Keep both colours visible when two real responses coincide, without offsetting either measurement.
        if (compare) curve (b, bCount, blue, 3.4f);
        curve (a, aCount, gold, compare ? 1.6f : 2.0f);
    }
    g.setColour (gold);
    if (! compare)
    {
        drawLabel (g, context, TextRole::legend, "RESPONSE", legend, juce::Justification::centredLeft);
        return;
    }
    auto left = legend.removeFromLeft (legend.getWidth() / 2);
    drawPairedLegend (g, context, pairedLegend ("A", frame.a_label, frame.a_label_len),
               left.reduced (2, 0), juce::Justification::centredLeft);
    g.setColour (blue);
    drawPairedLegend (g, context, pairedLegend ("B", frame.b_label, frame.b_label_len),
               legend.reduced (2, 0), juce::Justification::centredLeft);
}

#include "HyphaMeasureSoundPainter.h"
}
#include "HyphaMeasureModeControls.h"
namespace
{
// The stopped reason sits inside the panel frame with the same breathing room as the inventory title.
constexpr int reasonInsetX = 10, reasonInsetY = 5;
struct ReasonPlan { juce::Rectangle<int> room; juce::Font font; bool inRow {}; bool inMain {}; int band {}; };
ReasonPlan planReason (const presentation::Context& context, const MeasurePresentation& view,
                       juce::Rectangle<int> body, bool resultCanBeSaved)
{
    ReasonPlan plan;
    auto area = body.reduced (8);
    auto actions = area.removeFromTop (32).removeFromTop (26);
    actions.removeFromRight (modeControlWidth (actions.getWidth()));
    plan.room = AutoActionStrip (actions, resultCanBeSaved, view.resultsRoom, view.autoRunExtra).help.withHeight (30);
    plan.room.removeFromLeft (juce::jmin (view.autoChoiceWidth, plan.room.getWidth()));
    if (view.disabledReason.isEmpty() || view.active()) return plan;
    plan.font = labelFont (context, TextRole::status, typography::Composition::visualization);
    // Use the same status typography in the row only for a complete, legible
    // one-liner. Do not squeeze stopped guidance beside Save result.
    if (! view.muteNotice && ! view.disabledReason.containsChar ('\n') && plan.room.getWidth() >= 124
        && text_style::shownWidth (plan.font, view.disabledReason) <= plan.room.getWidth() - 2 - checking_mark::room (view.checkingPhase))
    {
        plan.inRow = true;
        return plan;
    }
    if (briefReasonOnHeader (view, MeasureLayout (area).inventory (view.automatic.rows.size()))) return plan;
    // Otherwise keep the full status-size reason across the panel below the row.
    plan.band = int (std::ceil (text_style::shownWrappedHeight (view.disabledReason, plan.font, juce::jmax (1, area.getWidth() - reasonInsetX * 2 - checking_mark::room (view.checkingPhase))))) + reasonInsetY * 2;
    // A window too small to keep the inventory under that band: the reason takes the plot's place
    // instead (the inventory, its results and the pager stay), never the other way round.
    const auto rows = view.automatic.rows.size();
    const auto before = MeasureLayout (area).inventory (rows);
    const auto keepsInventory = [&] (int band) {
        return MeasureLayout (area.withTrimmedTop (band)).inventory (rows).keepsAutoInventoryUnderHeader (before, rows); };
    if (! keepsInventory (plan.band))
    {
        const auto bodyFont = labelFont (context, TextRole::body, typography::Composition::visualization);
        const auto bodyBand = int (std::ceil (text_style::shownWrappedHeight (
            view.disabledReason, bodyFont, juce::jmax (1, area.getWidth() - reasonInsetX * 2)))) + reasonInsetY * 2;
        if (before.compactInventory && keepsInventory (bodyBand))
        {
            plan.font = bodyFont;
            plan.band = bodyBand;
        }
        else
        {
            plan.band = 0;
            plan.inMain = true;
        }
    }
    return plan;
}
}
int autoReasonBand (const presentation::Context& context, const MeasurePresentation& view,
                    juce::Rectangle<int> body, bool resultCanBeSaved)
{
    return planReason (context, view, body, resultCanBeSaved).band;
}

void paint (juce::Graphics& g, juce::Rectangle<int> body, bool sound, bool signal,
            const presentation::Context& context, const juce::String& caption,
            const KirinMeasureSoundView& soundView, const juce::String& soundMissing,
            const KirinMeasureAbView* ab, std::uint8_t abStatus, bool compare, bool disclosureBlocked, bool resultCanBeSaved,
            const juce::String& soundTime, const MeasurePresentation* session, bool signalAbActions)
{
    auto area = body.reduced (8);
    auto actions = area.removeFromTop (32).removeFromTop (26);
    actions.removeFromRight (modeControlWidth (actions.getWidth()));
    if (! disclosureBlocked && sound && soundView.count != 0)
    {
        g.setColour (juce::Colour { 0xffe0bd7e });
        if (resultCanBeSaved)
        {
            actions.removeFromLeft (110 + (session != nullptr ? session->resultsRoom : 0));
            if (actions.getWidth() >= 125)
                drawLabel (g, context, TextRole::status, "400 ms   " + soundTime,
                           actions, juce::Justification::centredLeft);
        }
        else if (! actions.isEmpty()) // a narrow window still says why there is no Save result (Astra 12-13 C-1)
            drawLabel (g, context, TextRole::status, "Keep playing to save",
                       actions.withTrimmedLeft (session != nullptr ? session->resultsRoom : 0), juce::Justification::centredLeft, 2);
    }
    if (area.isEmpty()) return;
    g.setColour (juce::Colour { 0xff201e1b });
    g.fillRoundedRectangle (area.toFloat(), 5.0f);
    g.setColour (juce::Colour { 0xff756c5c });
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 5.0f, 1.0f);
    const auto mode = selectedMode (sound, signal);
    static const MeasurePresentation empty;
    const auto& view = session != nullptr ? *session : empty;
    if (! disclosureBlocked && ! compare && mode != Mode::sound
        && paintTwoPress (g, context, area, view, mode == Mode::automatic)) return;
    if (! disclosureBlocked && mode == Mode::automatic)
    {
        const auto plan = planReason (context, view, body, resultCanBeSaved);
        if (plan.inRow)
        {
            g.setColour (juce::Colour { 0xffe0bd7e });
            g.setFont (labelFont (plan.font, plan.font.getHeight()));
            text_style::drawText (g, view.disabledReason, checking_mark::paint (g, plan.room, view.checkingPhase), juce::Justification::centredLeft, false);
        }
        else if (plan.band > 0)
        {
            const auto band = area.removeFromTop (plan.band);
            g.setColour (juce::Colour { 0xffe0bd7e });
            g.setFont (labelFont (plan.font, plan.font.getHeight()));
            if (! view.noticeSaysHeading()) // the notice stands there instead
                drawBalancedReason (g, view.disabledReason, checking_mark::paint (g, band.reduced (reasonInsetX, reasonInsetY), view.checkingPhase));
        }
        const auto layout = MeasureLayout (area).inventory (view.automatic.rows.size());
        paintAuto (g, context, view, layout, resultCanBeSaved);
        if (plan.inMain)
        {
            // The plot's place first; if the reason still does not fit there, the whole panel above the pager
            // (then from the header's top). The pager and Save result are never covered.
            const auto height = [&] (juce::Rectangle<int> r) {
                return int (std::ceil (text_style::shownWrappedHeight (view.disabledReason, plan.font, juce::jmax (1, r.getWidth() - 6)))) + 4; };
            const auto wideBelow = juce::Rectangle<int> (layout.main.getX(), layout.header.getBottom(),
                layout.rail.getRight() - layout.main.getX(), layout.controls.getY() - layout.header.getBottom());
            const auto wideAll = wideBelow.withTop (layout.header.getY());
            // Names set in two columns are covered whole, never one column of them.
            auto region = view.automatic.rows.empty() && layout.drawsCategoryOverview()
                && ! categoryOverviewFits (layout.rail.getHeight()) ? layout.categoryOverviewArea() : layout.main;
            auto font = plan.font;
            const auto bodyFont = labelFont (context, TextRole::body, typography::Composition::visualization);
            const auto bodyHeight = int (std::ceil (text_style::shownWrappedHeight (
                view.disabledReason, bodyFont, juce::jmax (1, region.getWidth() - 6)))) + 4;
            if (layout.compactInventory && height (region) > region.getHeight() && bodyHeight <= region.getHeight())
                font = bodyFont;
            else
            {
                if (height (region) > region.getHeight()) region = wideBelow;
                if (height (region) > region.getHeight()) region = wideAll;
            }
            const auto fullReasonHeight = [&] (Box r, const juce::Font& face) {
                return text_style::stop_reason::completeHeight (text_style::shownText (view.disabledReason),
                    face, r.reduced (3, 2).getWidth()); };
            const auto shown = text_style::shownText (view.disabledReason);
            bool dense = false;
            int denseInset = 2;
            if (fullReasonHeight (region, font) > region.getHeight() - 4)
            {
                // The regular compact region can be a few pixels short of
                // its last paragraph. Reuse the earliest fitting existing
                // region, keeping the pager and result controls below it.
                // At the shortest preset, the last permissible box can
                // borrow the empty panel padding above the inventory header.
                // Its bottom (and the pager/Save strip) never moves.
                const auto withTopPadding = wideAll.withTop (area.getY() + 1);
                for (const auto box : { layout.main, wideBelow, wideAll, withTopPadding })
                {
                    const auto inset = box == withTopPadding ? 1 : 2;
                    const auto inner = box.reduced (3, inset);
                    const auto study = text_style::stop_reason::tightRows (shown, bodyFont, inner.getWidth());
                    if (! inner.isEmpty() && study.height() <= inner.getHeight())
                    {
                        region = box;
                        font = bodyFont;
                        dense = true;
                        denseInset = inset;
                        break;
                    }
                }
            }
            g.setColour (juce::Colour { 0xff201e1b });
            g.fillRect (region);
            g.setColour (juce::Colour { 0xffe0bd7e });
            g.setFont (labelFont (font, font.getHeight()));
            const auto textRoom = region.reduced (3, denseInset);
            if (! dense || ! text_style::stop_reason::drawTightRows (
                    g, text_style::stop_reason::tightRows (shown, font, textRoom.getWidth()),
                    textRoom, juce::Justification::topLeft))
                drawBalancedReason (g, view.disabledReason, textRoom);
        }
        return;
    }
    const auto savedSignalHeader = mode == Mode::signal && ! disclosureBlocked && (resultCanBeSaved || view.resultsRoom > 0)
        ? signalDoneControls (body, MeasureLayout (area), context, signalAbActions, false, view.resultsRoom).headerWidth : 0;
    if (! disclosureBlocked && mode == Mode::signal && ! compare
        && paintSignalPresentation (g, body, area, context, caption, ab, view, resultCanBeSaved, savedSignalHeader)) return;
    if (! disclosureBlocked && mode == Mode::sound && paintSoundHero (g, area, context, soundView, soundMissing, caption)) return;
    const auto* name = mode == Mode::sound ? "SOUND" : "SIGNAL";
    g.setColour (juce::Colour { 0xffeee5d6 });
    auto heading = area.removeFromTop (24).reduced (8, 0).withTrimmedRight (savedSignalHeader);
    // At the smallest sizes the selected tab already names the mode.
    const auto font = labelFont (context, TextRole::status, typography::Composition::visualization);
    auto readout = caption;
    if (! signal && text_style::shownWidth (font, readout) > heading.getWidth())
        readout = readout.replace ("   ", " ").replace ("  ", " ");
    if (disclosureBlocked || compare || readout.isEmpty()
        || text_style::shownWidth (font, readout) + 85.0f <= heading.getWidth())
        drawLabel (g, context, TextRole::sectionTitle, name, heading.removeFromLeft (70),
                   juce::Justification::centredLeft);
    if (! disclosureBlocked && ! compare && readout.isNotEmpty())
    {
        const bool wrap = ! signal && text_style::shownWidth (font, readout) > heading.getWidth();
        if (wrap)
        {
            const auto height = int (std::ceil (text_style::shownWrappedHeight (readout, font, heading.getWidth())));
            heading.setBottom (area.removeFromTop (juce::jmax (0, height - heading.getHeight())).getBottom());
        }
        drawLabel (g, context, TextRole::status, readout, heading, juce::Justification::centredRight, wrap ? 2 : 1);
    }
    if (disclosureBlocked)
    {
        drawLabel (g, context, TextRole::status, "Available after Blind Compare",
                   area, juce::Justification::centred, 2);
        return;
    }
    if (mode == Mode::signal)
    {
        const auto* current = ab != nullptr ? &ab->current_harmonics : nullptr;
        const auto* a = compare && ab != nullptr ? &ab->a_harmonics : current;
        const auto* b = compare && ab != nullptr ? &ab->b_harmonics : nullptr;
        const bool haveResponse = ab != nullptr
            && (compare ? abStatus == KIRIN_MEASURE_AB_READY : ab->current_count != 0);
        const bool haveHarmonics = a != nullptr && a->measured_mask != 0
            && (b == nullptr || b->measured_mask != 0);
        if (haveHarmonics && !haveResponse)
        {
            paintHarmonics (g, area, context, *a, b, area.getWidth() >= 195 ? ab : nullptr);
            return;
        }
        if (haveHarmonics && area.getWidth() >= 335)
            paintHarmonics (g, area.removeFromRight (b == nullptr ? 93 : 135), context, *a, b);
        if (ab != nullptr && (compare || ab->current_count != 0))
            paintResponse (g, area, context, *ab, abStatus, compare);
        else
            paintEmptySignal (g, area, context, !haveHarmonics, resultCanBeSaved);
    }
    else if (mode == Mode::sound) paintSound (g, area, context, soundView,
                     soundMissing.isEmpty() ? juce::String ("Waiting for POST. Check playback") : soundMissing);
}
}
#include "measure/AutoTerrainPainter.cpp"
#include "measure/AutoInventoryPainter.cpp"
#include "measure/TwoPressPainter.cpp" // the press-2 question
#include "measure/SoundHeroPainter.cpp"
#include "measure/SignalPlanPainter.cpp"
#include "measure/SignalResultPainter.cpp"
#include "measure/ResultSheetBuilder.cpp"
