// Included by ProductAutoRows.h, inside namespace hypha::signal_product.
#pragma once

inline bool validLoad (const hypha::measure_face::ObservedPoint& p)
{
    if (! p.trial || ! p.levels || ! p.measured || ! p.selection.usable() || p.selection.edited
        || ! p.selection.locked || p.selection.repeats != 3 || p.selection.segments.size() != 1
        || p.selection.segments.front().wave != hypha::measure_face::Wave::pink) return false;
    const auto& time = p.levels->front();
    // time[3] is the callback size that ran, which can differ from the device buffer.
    if (! (time[3] >= 1. && time[3] <= 4096. && time[3] == std::floor (time[3]))) return false;
    const auto expected = autoCpuExpectedBlocks (
        autoCpuWindowFrames (p.selection.segments.front().frames, (*p.levels)[1][0]),
        static_cast<std::uint32_t> (time[3]));
    return std::isfinite (time[0]) && time[0] > 0. && std::isfinite (time[1]) && time[1] >= time[0]
        && expected && time[2] == expected && time[4] == p.selection.sampleRate;
}

// The same third Pink take, no second play; CPU reads host intervals, not coherence.
// Refused, it leaves the list as it is: a time that cannot be shown never costs
// the item that arrived with it.
inline bool acceptLoad (measure_face::AutoSnapshot& out, std::uint32_t ordinal)
{
    using namespace measure_face;
    const ObservedPoint* pink = nullptr;
    for (const auto& entry : out.points)
    {
        const auto& origin = entry.selection.origin;
        if (origin.ordinal == ordinal || origin.run != out.run || entry.selection.recipeCode == 44) return false;
        if (entry.selection.recipeCode != 13) continue;
        if (pink || ! origin.valid() || origin.ordinal >= ordinal || ! validLoad (entry)) return false;
        pink = &entry;
    }
    if (! pink) return false;
    ObservedPoint cpu;
    cpu.selection = pink->selection;
    cpu.selection.origin.ordinal = ordinal;
    cpu.selection.family = "CPU";
    cpu.selection.recipeCode = 44;
    cpu.levels = pink->levels;
    cpu.trial = pink->trial;
    cpu.measured = cpu.coherent = true;
    cpu.delta = cpu.low = cpu.levels->front()[0];
    cpu.high = cpu.levels->front()[1];
    out.points.push_back (std::move (cpu));
    return true;
}

// A finished list with a time that cannot be shown has one item fewer to its name.
inline unsigned unreadLoad (const measure_face::AutoSnapshot& out, bool finished) noexcept
{
    return finished && out.loadUnread ? 1u : 0u;
}

inline void exposeLoad (const measure_face::AutoSnapshot& out, measure_face::SignalSnapshot& signal,
                        const measure_face::ObservedPoint& p)
{
    using namespace measure_face;
    if (out.stage != SessionStage::complete || ! validLoad (p) || p.selection.recipeCode != 44) return;
    for (int i = 0; i < 2; ++i)
    {
        ResultSeries line;
        line.origin = p.selection.origin;
        line.plan = p.selection.plan;
        line.revision = out.revision;
        line.metric = Metric::load;
        line.unit = "ms"; line.reference = i == 0 ? "P50" : "P99"; line.band = "CHAIN";
        line.trial = p.trial;
        line.qualified = true;
        line.blocks = static_cast<unsigned> (p.levels->front()[2]); // validLoad checked the count
        SampleBin block;
        block.x = p.levels->front()[3];
        block.post = p.levels->front()[static_cast<size_t> (i)];
        block.coherent = true;
        line.bins.push_back (std::move (block));
        signal.results.push_back (std::move (line));
    }
}
