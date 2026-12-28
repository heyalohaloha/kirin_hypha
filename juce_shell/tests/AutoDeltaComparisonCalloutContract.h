#pragma once
#include "../src/measure/AutoDeltaComparisonCallout.h"
#include "../src/measure/AutoRunComparisonProvenance.h"

namespace hypha::tests::auto_delta_comparison
{
inline bool verifySavedPairWithMissingSide()
{
    using namespace hypha::measure_face::auto_comparison;
    const auto row = [] (std::uint64_t ord, std::uint64_t take, double hz, std::optional<double> value) {
        return Observation {{11, 0, 3, "L/R", Category::amplitude, Unit::dB, hz, -18., 4800, 0}, ord, take, value};
    };
    const Condition condition{"Fixture Host","VST3",48000,480,0};
    ReadOnlyRun folderCopy {{40,condition,true, {row(1,51,100.,-3.), row(2,52,1000.,-100.),
                                                 row(3,53,2500.,-30.), row(4,54,5000.,5.)}},
                            {Source::previousExplicitRead,11,40,false,true,{{40,2}}}};
    const ReadOnlyRun next{{60,condition,true, {row(1,61,100.,-3.), row(2,62,2500.,{}),
                                                row(3,63,5000.,2.), row(4,64,6000.,100.)}},
                            {Source::ordinaryObserved,11,60,false,true,{{60,3}}}};
    const auto merelyOpened = compareReadOnly (folderCopy, next);
    if (merelyOpened.availability != Availability::previousReadOnly || !merelyOpened.display.rows.empty())
        return false;
    folderCopy.origin.readerVerified = true; // isolated fixture, never set by the product launch callback
    const auto result = compareReadOnly (folderCopy, next);
    const auto& amp = result.display.cards[static_cast<std::size_t>(Category::amplitude)];
    if (result.availability != Availability::ready || result.display.rows.size() != 2
        || amp.matched != 2 || amp.unavailable != 3) return false;
    DeltaComparisonCallout graph (result.display, "TEST ONLY: two independent sources");
    graph.setSize (460, 440);
    const auto& plot = graph.plotted();
    const auto labels = graph.deltaAxisText();
    if (plot.points.size() != 2 || plot.points.front().hz != 100. || plot.points.front().deltaDb != 0.
        || plot.points.back().hz != 5000. || plot.points.back().deltaDb != -3.
        || labels[0] != "+3.00 dB" || labels[2] != juce::String::fromUTF8 (u8"\u22123.00 dB")) return false;
    auto singleShared = next;
    singleShared.values.ordinary[2].value.reset();
    const auto partial = compareReadOnly (folderCopy, singleShared);
    if (partial.availability != Availability::ready || partial.display.rows.size() != 1) return false;
    const auto single = makeFrequencyPlot(partial.display, 460, 160);
    return single.points.empty() && single.state == FrequencyPlot::State::noComparablePoints;
}

inline bool verify()
{
    if (! verifySavedPairWithMissingSide()) return false;
    using namespace hypha::measure_face::auto_comparison;
    const auto row = [] (double hz, double level, double a, double b, Unit unit = Unit::dB) {
        return Compared {{11, 0, 3, "L/R", Category::amplitude, unit, hz, level, 4800, 0}, a, b, b - a};
    };
    Result data;
    data.state = Result::State::ready;
    data.rows = {row (100., -18., 1., 1.), row (5000., -18., 1., 3.), row (1000., -18., 1., 2., Unit::dBc)};
    DeltaComparisonCallout single (data, "TEST ONLY: six summary cases");
    const auto middle = DeltaComparisonCallout::contentBoundsForEditor (600, 400);
    const auto tiny = DeltaComparisonCallout::contentBoundsForEditor (300, 200);
    const auto predicted = DeltaComparisonCallout::layOut (middle).graph;
    const auto predictedSmall = DeltaComparisonCallout::layOut (tiny).graph;
    if (makeFrequencyPlot (data, predicted.getWidth(), predicted.getHeight()).state != FrequencyPlot::State::ready
        || makeFrequencyPlot (data, predictedSmall.getWidth(), predictedSmall.getHeight()).state != FrequencyPlot::State::compactText) return false;
    single.setSize (middle.getWidth(), middle.getHeight());
    if (single.plotFrame() != predicted) return false;
    const auto& one = single.plotted();
    if (one.state != FrequencyPlot::State::ready || one.points.size() != 2 || one.points.front().deltaDb != 0.
        || one.points.back().deltaDb != 2. || one.points.back().hz != 5000.) return false;
    const auto firstScale = single.deltaAxisText();
    if (firstScale[0] != "+2.00 dB" || firstScale[1] != "0 dB" || firstScale[2] != juce::String::fromUTF8 (u8"\u22122.00 dB")) return false;
    const auto frame = single.plotFrame();
    if (single.deltaAxisFrame (float (frame.getY() + one.plotTop)).intersects (single.plotLegendFrame()))
        return false; // the top dB tick and the Japanese/English caption have separate boxes
    const auto rendered = single.createComponentSnapshot (single.getLocalBounds());
    const auto p = one.points.front();
    const auto ink = juce::Colour {0xff69d9de};
    if (! rendered.isValid()
        || rendered.getPixelAt (frame.getX() + juce::roundToInt (p.x), frame.getY() + juce::roundToInt (p.y)) != ink)
        return false; // a true zero has a visible point, not a fabricated missing-frequency dot
    const auto rightmost = one.points.back().x;
    single.setSize (250, 340);
    if (single.plotted().state != FrequencyPlot::State::compactText || ! single.plotted().points.empty()
        || single.deltaAxisText()[1].isNotEmpty()) return false;

    auto wide = data;
    wide.rows[1] = row (5000., -18., 0., -100.);
    DeltaComparisonCallout threeDigits (wide, "TEST ONLY: wide ticks");
    threeDigits.setSize (middle.getWidth(), middle.getHeight());
    const auto& scaled = threeDigits.plotted();
    if (scaled.points.size() != 2 || scaled.topDeltaDb != 100.) return false;
    const auto tickBox = threeDigits.deltaAxisFrame (float (frame.getY() + scaled.plotTop));
    const auto face = DeltaComparisonCallout::axisFont();
    for (const auto& tick : threeDigits.deltaAxisText())
        if (face.getStringWidthFloat (tick) > tickBox.getWidth()) return false;
    if (tickBox.getRight() > frame.getX() + scaled.points.front().x - 2.5
        || std::abs (scaled.points.back().x - rightmost) > 0.01) return false;

    data.rows.push_back (row (200., -12., 0., -2.));
    data.rows.push_back (row (1600., -12., -1., -4.));
    DeltaComparisonCallout multiple (data, "TEST ONLY: same input only");
    multiple.setSize (460, 440);
    auto* choice = dynamic_cast<juce::ComboBox*> (multiple.findChildWithID ("auto-compared-frequency-condition"));
    if (! choice || choice->getNumItems() != 2 || choice->getSelectedId() != 0
        || multiple.plotted().state != FrequencyPlot::State::chooseSlice || ! multiple.plotted().points.empty()
        || multiple.deltaAxisText()[0].isNotEmpty()) return false;
    choice->setSelectedId (2, juce::sendNotificationSync);
    const auto& picked = multiple.plotted();
    const auto nextScale = multiple.deltaAxisText();
    if (nextScale[0] != "+3.00 dB" || nextScale[2] != juce::String::fromUTF8 (u8"\u22123.00 dB")) return false;
    return picked.state == FrequencyPlot::State::ready && picked.selected && picked.selected->inputDbfs == -12.
        && picked.points.size() == 2 && picked.points.front().hz == 200. && picked.points.back().hz == 1600.
        && picked.points.back().deltaDb == -3.;
}
}
