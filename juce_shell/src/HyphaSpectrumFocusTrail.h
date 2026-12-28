#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>

#include "HyphaSpectrumUiContract.h"
#include "kirin_hypha_ffi.h"

namespace hypha::spectrum_focus
{
    constexpr size_t focusTrailSeconds = 6u;
    constexpr size_t focusTrailCapacity = static_cast<size_t> (
        ui_contract::spectrumPresentationHz) * focusTrailSeconds;

    using DeltaBins = std::array<float, KIRIN_SPECTRUM_BAND_COUNT>;
    using Validity = std::array<uint8_t, KIRIN_SPECTRUM_BAND_COUNT>;

    enum class AppendResult
    {
        appended,
        gapAppended,
        duplicateIgnored,
        discontinuityReset,
        rejected,
    };

    // UI-thread-only, fixed-capacity presentation history. It stores exact display snapshots and
    // their shared PRE/POST sample endpoints. Missed UI polls remain sparse timestamped gaps, so
    // paint never invents a time point, resets useful history, or smooths the live Δ.
    class FocusTrailHistory final
    {
    public:
        AppendResult append (int64_t presentationEndSamples,
                             uint32_t sampleRate,
                             const DeltaBins& displayDelta) noexcept;
        AppendResult append (int64_t presentationEndSamples,
                             uint32_t sampleRate,
                             const DeltaBins& displayDelta,
                             const Validity& valid) noexcept;
        AppendResult append (int64_t presentationEndSamples,
                             uint32_t sampleRate,
                             const DeltaBins& displayDelta,
                             const Validity& valid,
                             const Validity& told) noexcept;
        void clear() noexcept;

        bool empty() const noexcept { return count == 0u; }
        size_t size() const noexcept { return count; }
        uint32_t currentSampleRate() const noexcept { return sampleRate; }
        int64_t endpointAt (size_t chronologicalIndex) const noexcept;
        float valueAt (size_t chronologicalIndex, float normalisedBand) const noexcept;
        // What the line may show: valueAt, but NaN where the difference could not be told.
        float shownAt (size_t chronologicalIndex, float normalisedBand) const noexcept;
        double ageSecondsAt (size_t chronologicalIndex) const noexcept;
        bool hasGapBetween (size_t earlierIndex, size_t laterIndex) const noexcept;

    private:
        struct Frame
        {
            int64_t presentationEndSamples = 0;
            DeltaBins displayDelta {};
            Validity valid {};
            std::bitset<KIRIN_SPECTRUM_BAND_COUNT> told;
        };

        size_t physicalIndex (size_t chronologicalIndex) const noexcept;
        void discardOldest() noexcept;
        void trimToVisibleHorizon (int64_t newestEndpoint) noexcept;

        std::array<Frame, focusTrailCapacity> frames {};
        size_t start = 0u;
        size_t count = 0u;
        uint32_t sampleRate = 0u;
    };

    static_assert (focusTrailCapacity == 180u,
                   "Focus Trail must retain exactly six seconds at the 30 Hz presentation rate");
    static_assert (sizeof (FocusTrailHistory) < 256u * 1024u,
                   "Focus Trail UI storage must remain below the 256 KiB budget");
}
