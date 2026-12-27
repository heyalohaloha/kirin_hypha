// Included by ProductAutoRows.h, inside namespace hypha::signal_product.
// Message thread only.
// A continued list may go back to the head of a group it has to measure again,
// or to the start when the setup changed: the old rows leave the screen first.
#pragma once

inline bool rewindAuto (measure_face::AutoSnapshot& out, const NativeResult& p, std::vector<FloorUse>& upperBounds)
{
    if (! out.measured || out.run != p.session || p.ordinal > out.lastOrdinal) return false;
    const auto again = [&] (const measure_face::PointId& id) { return id.run == p.session && id.ordinal >= p.ordinal; };
    if (again (out.dynamicsGainUnchanged)) out.dynamicsGainUnchanged = {};
    for (const auto& point : out.points)
        if (again (point.selection.origin) && point.selection.recipeCode == 12) out.compressorEstimate.reset();
    out.points.erase (std::remove_if (out.points.begin(), out.points.end(),
        [&] (const auto& point) { return again (point.selection.origin); }), out.points.end());
    upperBounds.erase (std::remove_if (upperBounds.begin(), upperBounds.end(),
        [&] (const auto& use) { return again (use.origin); }), upperBounds.end());
    for (auto& row : out.rows)
        if (again (row.origin)) row = { row.title, juce::String::fromUTF8 (u8"—"), {}, {}, {} };
    return true;
}
inline void finishAutoRow (measure_face::AutoSnapshot& out, const NativeResult& p)
{
    out.lastOrdinal = p.ordinal;
    if ((p.gaps >> 31) != 0 && ! p.finished) out.status = "Measuring again from the start.";
}
