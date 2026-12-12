#include "ReferenceWatchBalance.h"
#include "ReferenceTextEdges.h"
#include "../HyphaReferenceOverlay.h"
#include <array>
#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
namespace
{
constexpr unsigned bands = 64, maximumRows = 32;
constexpr auto missing = std::numeric_limits<float>::quiet_NaN();

KirinWatchRefText borrowed (const juce::String& text) noexcept
{
    if (text.isEmpty()) return {};
    return { reinterpret_cast<const uint8_t*> (text.toRawUTF8()),
             static_cast<std::size_t> (text.getNumBytesAsUTF8()) };
}
juce::String displayName (const juce::String& text)
{
    juce::String name;
    auto cursor = text.getCharPointer();
    for (int bytes = 0; ! cursor.isEmpty();)
    {
        const auto ch = cursor.getAndAdvance();
        if (ch < 0x20 || (ch >= 0x7f && ch <= 0x9f) || ch == '/' || ch == '\\') return {};
        const int width = ch < 0x80 ? 1 : ch < 0x800 ? 2 : ch < 0x10000 ? 3 : 4;
        if (bytes + width <= 96)
        {
            name += juce::String::charToString (ch);
            bytes += width;
        }
        else
            bytes = 97; // Continue validating; never share the prefix of a path.
    }
    name = reference_text::trimEdges (name);
    return name == "." || name == ".." ? juce::String {} : name;
}
float level (float db) noexcept
{
    return std::isfinite (db) && db >= -300.0f && db <= 120.0f ? db : missing;
}
ReferenceWatchBalance::Curve curve (const std::vector<double>& hz, const std::vector<float>& db)
{
    if (hz.size() != bands || db.size() != bands) return {};
    double previous = 0;
    for (const auto center : hz)
    {
        if (!std::isfinite (center) || center < 20 || center > 20000 || center <= previous) return {};
        previous = center;
    }
    auto safe = db;
    for (auto& value : safe) value = level (value);
    return { hz, std::move (safe) };
}
}

KirinWatchRefBalanceCurve ReferenceWatchBalance::Curve::wire() const noexcept
{
    return centers.empty() ? KirinWatchRefBalanceCurve {} : KirinWatchRefBalanceCurve {
        centers.data(), medians.data(), centers.size()
    };
}

std::shared_ptr<const ReferenceWatchBalance> ReferenceWatchBalance::capture (
    const reference_ui::State& state, bool freshA)
{
    using Drawing = BalanceOverlay::Drawing;
    if (!state.overlay.all || state.songs.size() > 16
        || (state.targetsEnabled && state.targets.collection.items.size() > 16)) return {};
    auto snapshot = std::make_shared<ReferenceWatchBalance>();
    snapshot->drawing = state.overlay.drawing == Drawing::lines ? 1
        : state.overlay.drawing == Drawing::shape ? 2 : 3;
    const auto items = reference_ui::overlayItems (state);
    snapshot->rows.reserve (items.size());
    for (const auto& item : items)
    {
        if (! BalanceOverlay::validId (item.id)) return {};
        const auto gain = std::isfinite (item.drawGainDb) && std::abs (item.drawGainDb) <= 120.0
            ? item.drawGainDb : static_cast<double> (missing);
        snapshot->rows.push_back ({ item.id, displayName (item.name),
            item.drawable() ? curve (*item.centers, *item.medians) : Curve {}, gain, item.target });
    }
    for (const auto& line : state.overlay.lines)
    {
        const auto at = std::find_if (items.begin(), items.end(), [&] (const auto& item) { return item.id == line.id; });
        if (at == items.end()) continue; // Old selection no longer belongs to the current list.
        if (line.colour < 0 || line.colour > 63) return {};
        snapshot->lines.push_back ({ static_cast<std::size_t> (at - items.begin()), static_cast<uint8_t> (line.colour) });
    }
    if (snapshot->lines.size() > maximumRows) return {};
    if (snapshot->drawing != 1)
    {
        auto shape = reference_ui::overlayShape (items, state.overlay.drawing == Drawing::allShape);
        snapshot->shape = curve (shape.centers, shape.mean);
        if (!snapshot->shape.centers.empty() && shape.low.size() == bands && shape.high.size() == bands
            && shape.count > 0 && shape.count <= static_cast<int> (maximumRows))
        {
            snapshot->shapeCount = static_cast<uint8_t> (shape.count);
            snapshot->unmatched = shape.unmatched;
            snapshot->low = std::move (shape.low);
            snapshot->high = std::move (shape.high);
            for (unsigned i = 0; i < bands; ++i)
            {
                auto &lo = snapshot->low[i], &mean = snapshot->shape.medians[i], &hi = snapshot->high[i];
                lo = level (lo); hi = level (hi);
                if (std::isfinite (lo) && std::isfinite (mean) && std::isfinite (hi) && lo <= hi)
                    mean = std::clamp (mean, lo, hi);
                else
                    lo = mean = hi = missing;
            }
        }
    }
    if (freshA && state.aKirin && state.aKirin->frames >= 30)
    {
        const auto aligned = [&] (const auto& grid) { return blauertBandsAligned (state.aKirin->centersHz, grid); };
        const auto match = snapshot->drawing == 1
            ? std::all_of (items.begin(), items.end(), [&] (const auto& item) {
                  return item.line == nullptr || !item.drawable() || aligned (*item.centers);
              })
            : snapshot->shapeCount == 0 || aligned (snapshot->shape.centers);
        if (match) snapshot->a = curve (state.aKirin->centersHz, state.aKirin->medianDb);
    }
    return snapshot;
}

bool ReferenceWatchBalance::submit (KirinHypha* handle, std::uint64_t reference, std::uint64_t snapshot) const noexcept
{
    if (rows.size() > maximumRows || lines.size() > maximumRows) return false;
    std::array<KirinWatchRefBalanceRow, maximumRows> row;
    std::array<KirinWatchRefBalanceLine, maximumRows> line;
    for (unsigned i = 0; i < rows.size(); ++i)
        row[i] = { borrowed (rows[i].id), borrowed (rows[i].name), static_cast<uint8_t> (i + 1),
                   static_cast<uint8_t> (rows[i].target), rows[i].gain, rows[i].curve.wire() };
    for (unsigned i = 0; i < lines.size(); ++i)
        line[i] = { borrowed (rows[lines[i].row].id), lines[i].colour };
    const KirinWatchReferenceBalanceV1 wire { snapshot, 1, drawing, a.wire(),
        rows.empty() ? nullptr : row.data(), rows.size(), lines.empty() ? nullptr : line.data(), lines.size(),
        shapeCount == 0 ? KirinWatchRefBalanceShape {} : KirinWatchRefBalanceShape {
            shape.centers.data(), shape.medians.data(), low.data(), high.data(), bands,
            shapeCount, static_cast<uint8_t> (unmatched) } };
    return kirin_hypha_watch_set_reference_balance (handle, reference, &wire, sizeof (wire)) == 1;
}
}
