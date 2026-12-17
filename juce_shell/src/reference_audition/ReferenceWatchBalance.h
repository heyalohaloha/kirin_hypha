#pragma once

#include "kirin_hypha_watch_reference_series_ffi.h"
#include <juce_core/juce_core.h>
#include <cstdint>
#include <memory>
#include <vector>

namespace hypha::reference_ui { struct State; }

namespace hypha::reference_audition
{
struct ReferenceWatchBalance
{
    struct Curve
    {
        std::vector<double> centers;
        std::vector<float> medians;
        KirinWatchRefBalanceCurve wire() const noexcept;
    };
    struct Row
    {
        juce::String id, name;
        Curve curve;
        double gain = 0.0;
        bool target = false;
    };
    struct Line { std::size_t row; std::uint8_t colour; };

    static std::shared_ptr<const ReferenceWatchBalance> capture (const reference_ui::State&, bool freshA);
    bool submit (KirinHypha*, std::uint64_t reference, std::uint64_t snapshot) const noexcept;

    std::vector<Row> rows;
    std::vector<Line> lines;
    Curve a, shape;
    std::vector<float> low, high;
    std::uint8_t drawing = 0, shapeCount = 0;
    bool unmatched = false;
};
}
