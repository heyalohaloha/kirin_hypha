// Included once, after the editor declaration, by PluginEditorOperations.cpp.
#include "../HyphaDisplayNumber.h"
#include "../HyphaDisplayDecimal.h"
#include "AutoRunComparisonAdapter.h"
#include "AutoRunComparisonIntent.h"
#include "AutoDeltaComparisonCallout.h"
#include "AutoComparisonCurves.h"
#include <tuple>
#include <utility>

namespace { constexpr int compareAutoPrevious = 495, compareAutoPin = 496, compareAutoView = 497; }

hypha::measure_face::auto_comparison::Intent KirinHyphaEditor::autoComparisonIntent() const
{
   #if defined (KIRIN_HYPHA_U07Q)
    return {}; // This normal UI choice is not offered in the diagnostic target.
   #else
    if (! isPost || informationBlockedByBlind()) return {};
    const auto* view = observatoryView.currentAutoComparison();
    return view ? hypha::measure_face::auto_comparison::Intent { view->run, view->revision, view->fileToken }
                : hypha::measure_face::auto_comparison::Intent {};
   #endif
}

void KirinHyphaEditor::showAutoComparison (bool pin, const hypha::measure_face::auto_comparison::Intent& offered, std::uint64_t mode, std::uint64_t pair)
{
    using namespace hypha::measure_face::auto_comparison;
    using hypha::i18n::tr;
    if (! isVisible() || (getPeer() && ! isShowing())
        || ! acceptReadOnlyIntent (offered, autoComparisonIntent(),
              observatoryView.measureFileModeGeneration() == mode,
              hypha::live_compare::Authority::sameSettledTicket (pair, processorRef.restoreOrPairTicket()),
              processorRef.measureFilePresentation())) return;
    const auto* presented = observatoryView.currentAutoComparison();
    if (! presented) return;
    auto current = captureObservedForComparison (*presented, pair);
    if (! current.values.id) { showActionNotice ("Not comparable"); return; }
    if (pin)
    {
        autoComparisonA = std::make_shared<ReadOnlyRun> (std::move (current));
        autoComparisonCurveA = std::make_shared<Curve> (curveOf (*presented));
        autoComparisonPair = pair;
        showActionNotice ("AUTO result kept as A in this window");
        return;
    }
    if (! autoComparisonA || autoComparisonA->origin.logicalRun == current.origin.logicalRun)
    {
        showActionNotice ("Complete another AUTO measurement to compare");
        return;
    }
    if (autoComparisonPair != pair) { showActionNotice ("Conditions differ. Measure again with the same setup"); return; }
    const auto result = compareReadOnly (*autoComparisonA, current);
    if (result.availability == Availability::previousReadOnly)
    {
        showActionNotice ("A previous backup can be opened without comparing it.");
        return;
    }
    if (result.availability == Availability::sameLineage)
    {
        showActionNotice ("Complete another AUTO measurement to compare");
        return;
    }
    const auto& summary = result.display;
    if (summary.state != Result::State::ready)
    {
        showActionNotice ("Conditions differ. Measure again with the same setup");
        return;
    }
    if (result.availability != Availability::ready)
    {
        showActionNotice ("No common points. Repeat AUTO with the same plan.");
        return;
    }
    if (auto curves = autoComparisonCurveA ? pairCurves (*autoComparisonCurveA, curveOf (*presented), summary) : std::nullopt)
    {
        infoDialog = std::make_unique<CurvesWindow> (std::move (*curves), *this);
        hypha::dialog::ask (*infoDialog, *this);
        return;
    }
    // Without a response both lists measured, the matched values alone.
    juce::String text = tr ("Read-only comparison. The audio and saved results are unchanged.") + "\n\n";
    for (const auto& card : summary.cards)
    {
        text << tr (hypha::measure_face::MeasureLayout::inventoryTitle (static_cast<int> (card.category))) << "  ";
        if (! card.matched) text << tr ("Not comparable");
        else text << tr ("Comparable points") << " " << static_cast<int> (card.matched);
        if (card.unavailable)
            text << "  /  " << tr ("Points not comparable") << " " << static_cast<int> (card.unavailable);
        text << "\n";
    }
    const auto top = largestByUnit (summary, Unit::dB);
    if (noLevelDifference (summary))
        text << "\n" << tr ("No level difference in comparable points") << "\n";
    else
    {
        if (! top.empty()) text << "\n" << tr ("Largest level differences (B minus A)") << "\n";
        for (const auto& r : top)
        {
            const auto shown = hypha::display_decimal::rounded (r.delta, 2) + 0.0;
            const auto value = shown == 0. && r.delta != 0.
                ? juce::String::fromUTF8 (r.delta > 0. ? u8"+<0.01" : u8"−<0.01")
                : juce::String (shown > 0. ? "+" : "") + hypha::display_number::fixed (shown, 2);
            text << hypha::display_number::fixedAscii (r.key.hz, 2) << " Hz  " << hypha::display_number::fixed (r.key.measuredPreDbfs.value_or (r.key.level), 2)
                << (r.key.measuredPreDbfs ? " dBFS PRE  " : " dBFS  ") << value << " dB\n";
        }
    }
    const auto box = DeltaComparisonCallout::contentBoundsForEditor (scaleRoot.getWidth(), scaleRoot.getHeight());
    const auto plotArea = DeltaComparisonCallout::layOut (box).graph;
    const auto graph = makeFrequencyPlot (summary, plotArea.getWidth(), plotArea.getHeight());
    if (graph.state == FrequencyPlot::State::ready || graph.state == FrequencyPlot::State::chooseSlice)
    {
        auto content = std::make_unique<DeltaComparisonCallout> (summary, text);
        content->setSize (box.getWidth(), box.getHeight());
        auto& anchor = observatoryView.operationsMenuAnchor();
        juce::CallOutBox::launchAsynchronously (std::move (content), scaleRoot.getLocalArea (&anchor, anchor.getLocalBounds()), &scaleRoot);
        return;
    }
    if (graph.state == FrequencyPlot::State::compactText) text << "\n\n" << tr ("See the matched values above");
    infoDialog = hypha::dialog::info (*this, tr ("Compare AUTO results"), text);
    hypha::dialog::ask (*infoDialog, *this);
}

void KirinHyphaEditor::appendAutoComparisonMenu (juce::PopupMenu& menu, int pin, int compare) const
{
    using hypha::i18n::tr;
    const auto offered = autoComparisonIntent(); if (! offered) return;
    menu.addItem (pin, tr ("Keep this AUTO result as A"));
    if (autoComparisonA && autoComparisonA->origin.logicalRun != offered.run
        && hypha::live_compare::Authority::sameSettledTicket (autoComparisonPair, processorRef.restoreOrPairTicket()))
        menu.addItem (compare, tr ("Compare AUTO results"));
}
