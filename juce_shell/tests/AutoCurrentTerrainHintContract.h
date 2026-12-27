#pragma once
#include "../src/measure/MeasureLayout.h"
#include "../src/measure/AutoCurrentTerrainHint.h"

namespace hypha::tests::current_terrain_hint
{
inline bool verify()
{
    using namespace hypha::measure_face;
    using namespace current_item;
    const juce::Rectangle<int> frame {20, 28, 860, 520};
    const MeasureLayout layout (frame);
    if (! layout.drawsTerrain() || layout.chart.isEmpty()) return false;
    MeasurePresentation none;
    none.automatic.run = none.automatic.autoObservedRun = 41;
    none.automatic.stage = SessionStage::measuring;
    none.automatic.rows.push_back ({ "DELAY", " ", " ", {}, {} });
    BodyKey key {2, 3, 105, 7, 9, 12};
    const ExpectedInput expected {key, 41, 17, 5, Phase::active, VisibleMode::autoMeasure};
    const auto poll = [&] (Item item, double hz, BodyKey native, std::uint64_t list = 41) {
        return ViewPoll {1, 900, expected, StatusInput {item, native, list, 17, 5, Tone {hz, -1200}}};
    };
    const auto with = [&] (const ViewPoll& snapshot)
    {
        auto view = none;
        view.currentAutoItem.replace (true, 41, 900, snapshot);
        return view;
    };
    const auto painter = [&] (const MeasurePresentation& view)
    {
        juce::Image image (juce::Image::ARGB, 900, 576, true);
        juce::Graphics g (image);
        paintAuto (g, hypha::presentation::forEditor (900, 576), view, layout, false);
        return image;
    };
    const auto differing = [&] (const juce::Image& a, const juce::Image& b)
    {
        int count = 0;
        for (int y = layout.chart.getY(); y < layout.chart.getBottom(); ++y)
            for (int x = layout.chart.getX(); x < layout.chart.getRight(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y)) ++count;
        return count;
    };
    const auto base = painter (none);
    auto present = with (poll (Item::Gain, 1024., key));
    const auto cue = painter (present);
    const auto marked = differing (cue, base);
    if (marked == 0 || marked > 90 || present.hitTestResult (layout.chart.getCentre().toFloat(), layout))
        return false;
    auto newTake = key;
    ++newTake.take;
    if (differing (base, painter (with (poll (Item::Gain, 1024., newTake)))) != 0
        || differing (base, painter (with (poll (Item::Gain, 1024., key, 39)))) != 0
        || differing (base, painter (with (poll (Item::Static, 1024., key)))) != 0
        || differing (base, painter (with (poll (Item::Gain, 20001., key)))) != 0)
        return false;
    none.automatic.stage = present.automatic.stage = SessionStage::complete;
    // Deliberately retain the prior view item: the painter must independently avoid a 'current' cue.
    return differing (painter (none), painter (present)) == 0;
}
}
