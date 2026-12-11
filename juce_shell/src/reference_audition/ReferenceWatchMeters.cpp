#include "ReferenceWatchMeters.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
namespace
{
constexpr auto absent = std::numeric_limits<double>::quiet_NaN();
enum Fact : unsigned { vu, lufsS, peak, psr, crest, spectrum, lufsI, space, monoSum };
constexpr auto safeSample = INT64_C (9007199254740991);

bool bit (unsigned word, unsigned index) noexcept { return (word & (1u << index)) != 0; }
bool usable (const KirinRefBoardSummary& row, unsigned index) noexcept
{
    if (! bit (row.valid_bits, index)) return false;
    const auto& window = row.windows[index];
    return window.host_end > window.host_start && window.host_end >= -safeSample && window.host_end <= safeSample
        && window.source_start >= 0 && window.source_end > window.source_start;
}
bool sameEnd (const KirinRefBoardWindow& a, const KirinRefBoardWindow& b) noexcept
{
    return a.host_end == b.host_end && a.source_end == b.source_end && a.filter_origin_host == b.filter_origin_host;
}
double within (double value, double lo, double hi) noexcept
{
    return std::isfinite (value) && value >= lo && value <= hi ? value : absent;
}
}

bool ReferenceWatchMeterReceipt::sameObservation (const ReferenceWatchMeterReceipt& previous) const noexcept
{
    return std::equal (summary.identity, summary.identity + 8, previous.summary.identity);
}

std::optional<KirinWatchReferenceMetersV1> ReferenceWatchMeterReceipt::matchedCue (int64_t sourceStart, int64_t sourceEnd) const noexcept
{
    const auto& row = summary;
    if (sourceStart < 0 || sourceEnd <= sourceStart || row.format[2] != KIRIN_REF_BOARD_ROLE_C || row.format[0] < 8000 || row.format[0] > KIRIN_REF_BOARD_MAX_RATE
        || row.format[1] < 1 || row.format[1] > 2) return std::nullopt;
    if (std::any_of (row.identity, row.identity + 8, [] (auto id) { return id == 0; })) return std::nullopt;
    const auto inCue = [&] (unsigned i) {
        return usable (row, i) && row.windows[i].source_start >= sourceStart && row.windows[i].source_end <= sourceEnd;
    };
    const KirinRefBoardWindow* newest = nullptr;
    for (unsigned i = 0; i <= monoSum; ++i)
        if (inCue (i) && (newest == nullptr || row.windows[i].host_end > newest->host_end))
            newest = &row.windows[i];
    if (newest == nullptr) return std::nullopt;
    const auto ready = [&] (unsigned i) { return inCue (i) && sameEnd (row.windows[i], *newest); };
    const auto scalar = [&] (unsigned slot, unsigned index, double lo, double hi)
    { return ready (slot) && bit (row.scalar_bits, index) ? within (row.scalars[index], lo, hi) : absent; };
    KirinWatchReferenceMetersV1 wire {};
    wire.scope = 1; wire.level = 1; wire.side = 2; // CUE / applied MATCH / C; never infer an A reading.
    wire.channels = static_cast<uint8_t> (row.format[1]);
    wire.sample_rate_hz = row.format[0];
    wire.end_sample_exclusive = newest->host_end;
    wire.lufs_s = scalar (lufsS, 2, -150.0, 60.0);
    wire.true_peak = scalar (peak, 3, -150.0, 60.0);
    wire.psr = scalar (psr, 4, -150.0, 150.0);
    wire.crest = scalar (crest, 5, 0.0, 150.0);
    wire.lufs_i = bit (row.warm_flags, 1) ? scalar (lufsI, 6, -150.0, 60.0) : absent;
    wire.vu_dbfs_300ms[0] = row.warm_cells >= 3 ? scalar (vu, 0, -150.0, 0.0) : absent;
    wire.vu_dbfs_300ms[1] = row.warm_cells >= 3 && wire.channels == 2 ? scalar (vu, 1, -150.0, 0.0) : absent;
    wire.correlation = wire.balance_db = wire.mono_sum_approximate_below_hz = absent;
    std::fill_n (wire.mono_sum_db, 32, absent);
    if (wire.channels == 2 && row.warm_cells >= 30 && ready (Fact::space))
    {
        wire.correlation = scalar (Fact::space, 7, -1.0, 1.0);
        wire.balance_db = scalar (Fact::space, 8, -150.0, 150.0);
        if (row.balance_state == 1 && std::isfinite (wire.balance_db)) wire.balance_state = 1;
        else if (row.balance_state == 2 || row.balance_state == 3) wire.balance_state = static_cast<uint8_t> (row.balance_state);
        if (wire.balance_state != 1) wire.balance_db = absent;
        if (hasSpace && space.density_valid == 1)
        {
            wire.field_density = space.density;
            wire.field_len = sizeof (space.density);
            wire.field_observations = 30;
        }
        if (hasSpace && ready (monoSum))
        {
            bool any = false;
            for (unsigned i = 0; i < 32; ++i)
                if (bit (space.mono_mask, i))
                {
                    wire.mono_sum_db[i] = within (space.mono[i], -150.0, 150.0);
                    any = any || std::isfinite (wire.mono_sum_db[i]);
                }
            if (any) wire.mono_sum_approximate_below_hz = scalar (Fact::space, 9,
                std::numeric_limits<double>::min(), row.format[0] / 2.0);
        }
    }
    if (hasSpectrum && bit (row.warm_flags, 0) && ready (Fact::spectrum) && row.format[4] <= 1 && row.format[5] <= 2
        && (wire.channels == 2 || row.format[5] == 0)
        && std::all_of (spectrum.bins, spectrum.bins + 256, [] (float bin) { return std::isfinite (within (bin, -150.0, 60.0)); }))
    {
        wire.spectrum_scope = static_cast<uint8_t> (row.format[4] + 1);
        wire.spectrum_mode = static_cast<uint8_t> (row.format[5] + 1);
        wire.spectrum_primary_dbfs = spectrum.bins;
        wire.spectrum_primary_count = 256;
    }
    return wire;
}
}
