#pragma once
#include "ProductSignalTypes.h"
namespace hypha::live_compare { class ReaperPdcAdapter; }
namespace hypha::signal_product
{
enum class BufferSource : std::uint8_t { unknown, reaper, logicDevice, cubaseDriver, playbackEngine };
struct BufferEvidence
{
    std::uint32_t frames {};
    Word deviceIdentity {}, generation {}, observedAtNs {};
    BufferSource source {};
    bool valid {};
    std::uint8_t route {};
    Word topology {};
};
bool isCubaseStoppedRenderHost (const HostEvidence&) noexcept;
BufferEvidence readHostBuffer (const HostEvidence&, live_compare::ReaperPdcAdapter&);
}
