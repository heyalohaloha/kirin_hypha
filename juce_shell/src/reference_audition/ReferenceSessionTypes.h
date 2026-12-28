#pragma once

#include <cstdint>

namespace hypha::reference_audition
{
    struct ReferenceSessionIdentity
    {
        std::uint64_t sequence = 0;
        std::uint64_t auditionEpoch = 0;
        std::uint64_t outputGateToken = 0;

        bool valid() const noexcept
        {
            return sequence != 0 && auditionEpoch != 0;
        }
    };

    struct ReferenceBlindApproval
    {
        std::uint64_t calibration = 0;
        double attenuationDb = 0.0;
        bool valid() const noexcept { return calibration != 0 && attenuationDb > 0.0; }
        bool operator== (const ReferenceBlindApproval& other) const noexcept
        { return calibration == other.calibration && attenuationDb == other.attenuationDb; }
    };

    struct ReferenceSessionRetirement
    {
        std::uint64_t sequence = 0;
        std::uint64_t outputGateToken = 0;

        bool valid() const noexcept { return sequence != 0; }
    };
}
