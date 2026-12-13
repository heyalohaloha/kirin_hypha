#pragma once
#include "../signal/ProductSignalTypes.h"
#include "../HyphaPresentationContext.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace hypha::measure_face
{
using Box = juce::Rectangle<int>;
using Dot = juce::Point<float>;
struct MeasureLayout
{
    Box header, main, rail, controls, chart;
    explicit MeasureLayout (Box panel)
    {
        auto inside = panel.reduced (6);
        header = inside.removeFromTop (24);
        controls = inside.removeFromBottom (30);
        rail = inside.removeFromRight (juce::jlimit (112, 180, inside.getWidth() / 5));
        main = inside.withTrimmedRight (6);
        chart = main.reduced (42, 23);
    }
    int pageSize() const noexcept { return juce::jmax (1, rail.getHeight() / 56); }
    Box row (int index, int count) const noexcept
    {
        if (count <= 0 || index < 0 || index >= count) return {};
        return rail.withY (rail.getY() + (rail.getHeight() * index) / count)
                   .withHeight (rail.getHeight() / count).reduced (1, 2);
    }
    static Box content (Box body) { return body.reduced (8).withTrimmedTop (32); }
};

struct MeasurePresentation
{
    AutoSnapshot automatic;
    SignalSnapshot signal;
    int page {};
    std::optional<PointId> hitTestResult (Dot, const MeasureLayout&) const;
    bool selectResult (PointId id)
    {
        if (const auto* point = automatic.lookup (id))
        {
            signal.selection = point->selection;
            signal.selection.locked = true;
            signal.viewingPlan = true;
            return true;
        }
        return false;
    }
};

void paintAuto (juce::Graphics&, const presentation::Context&, const MeasurePresentation&, const MeasureLayout&);
bool paintSeries (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&);
void paintSignal (juce::Graphics&, const presentation::Context&, const SignalSnapshot&, const MeasureLayout&, const juce::String&);
}
