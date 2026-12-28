#pragma once
#include <memory>
#include "../src/HyphaChannelReadoutLayout.h"
#include "../src/HyphaHistoryInspection.h"
#include "../src/HyphaDisplayNumber.h"
#include <limits>
#include "../src/HyphaObservatoryView.h"
#include <cstdlib>
#include <iostream>

namespace hypha::tests
{
inline void verifyMetricPresentationWorkflow()
{
    const auto require = [] (bool ok, const char* message)
    { if (! ok) { std::cerr << "Metric presentation: " << message << '\n'; std::exit (EXIT_FAILURE); } };
    const double highest = 20.0 * std::log10((double)std::numeric_limits<float>::max());
    const double lowest = 20.0 * std::log10((double)std::numeric_limits<float>::denorm_min());
    require(display_number::fixedAscii(highest,1)=="770.6","finite maximum remains numeric");
    require(display_number::fixedAscii(lowest,1)=="-897.1","finite minimum remains signed");
    require(history_inspection::peakText(highest)=="+770.64","finite COPY plus sign and decimal");
    require(history_inspection::peakText(lowest)=="-897.07","finite COPY minus sign and decimal");
    for(double nonfinite : {std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity()})
        require(history_inspection::peakText(nonfinite)=="---","nonfinite COPY no old scalar");
    for (const auto preset : observatory::sizePresets)
    {
        const std::unique_ptr<observatory::View> viewHeap (new observatory::View(observatory::Role::post));
        auto& view = *viewHeap;
        view.setSize (preset.width, preset.height);
        juce::Image image (juce::Image::ARGB, preset.width, preset.height, true);
        juce::Graphics graphics (image);
        view.paintEntireComponent (graphics, true);
        // The compact sizes read S (3 s) as the current window and add the Session's MAX TP;
        // the larger sizes read M (400 ms).
        const bool compact = preset.width < 450;
        bool current = false, integrated = false, maximumPeak = false;
        for (int y = 0; y < preset.height; y += 5)
            for (int x = 0; x < preset.width; x += 5)
            {
                const auto help = view.metricHelpAt ({ x, y });
                current |= help.contains (compact ? "over 3 seconds" : "400 ms");
                integrated |= help.contains ("I counts playback in the order heard");
                maximumPeak |= help.contains ("Highest true peak (MAX TP)");
            }
        require (current && integrated, "current window and cumulative values explain their ranges on hover at every size");
        require (! compact || maximumPeak, "the compact MAX TP explains its Session range on hover");
        view.setDomain (observatory::Domain::reference);
        require (view.metricHelpAt (view.bodyBounds().getCentre()).isEmpty(),
                 "a page change cannot expose old metric help over Reference");
        if (preset.width < 600) continue;
        const auto context = presentation::forEditor (preset.width, preset.height);
        const auto font = monoFont (context, typography::TextRole::secondaryValue,
                                   typography::Composition::instrument);
        const auto stripWidth = observatory::channelStripWidth (context, preset.width == 900 ? 126 : 116);
        // The actual panel is reduced by 2 px each side, then inset by 5 px.
        const auto numeric = observatory::channelPeakValueArea ({ 0, 0, stripWidth - 14, (int) std::ceil (font.getHeight()) + 2 });
        for (const auto text : { "-14.5", "-114.5", "-897.1", "770.6", "728.5", "-728.5", "---" })
            require (tabularTextWidth (font, text) <= numeric.getWidth(),
                     "TP retains its existing font and complete signed value inside the numeric area");
    }
}
}
