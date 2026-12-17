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
// Separate evidence: a device buffer is not a qualified DAW processing setting.
struct MacDeviceBufferCandidate
{
    std::uint32_t deviceFrames {};
    Word deviceIdentity {}, generation {}, observedAtNs {};
};
// Read off the audio thread for per-host, per-wrapper comparison with the DAW setting.
MacDeviceBufferCandidate readMacDeviceBufferCandidate (const HostEvidence&);
bool isWindowsVst3WithoutDeviceBufferReadback (const HostEvidence&) noexcept;
bool isCubaseStoppedRenderHost (const HostEvidence&) noexcept;
BufferEvidence readHostBuffer (const HostEvidence&, live_compare::ReaperPdcAdapter&, bool separateLogicAu = false);
}
