#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <chrono>

namespace hypha::reference_audition::revision_detail
{
struct DeviceReadWindow
{
    explicit DeviceReadWindow (std::chrono::steady_clock::time_point end) : deadline (end) {}
    const std::chrono::steady_clock::time_point deadline;
    std::atomic<bool> cancelled {false}, adopted {false}, unavailable {false};
};
}

#if JUCE_MAC
#include "ReferenceDeviceIOProtocol.h"
#include <algorithm>

namespace hypha::reference_audition::revision_detail
{
class DeviceIO final
{
public:
    using Clock = std::chrono::steady_clock;
    DeviceIO (const juce::String&, Clock::time_point, const std::atomic<bool>&,
              const std::atomic<std::uint64_t>* retired = nullptr, std::uint64_t generation = 0);
    ~DeviceIO();
    DeviceIO (const DeviceIO&) = delete;
    DeviceIO& operator= (const DeviceIO&) = delete;
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    inline static std::atomic<const juce::File*> helperForTest {nullptr};
   #endif
    class Binding
    {
    public:
        explicit Binding (DeviceIO& io) : previous (current) { current = &io; }
        ~Binding() { current = previous; }
        Binding (const Binding&) = delete;
        Binding& operator= (const Binding&) = delete;
    private:
        DeviceIO* previous;
    };
    static DeviceIO* forPath (const juce::File& file)
    {
        return current && current->source == file ? current : nullptr;
    }

    bool stat (bool atPath, struct stat& info)
    {
        using namespace device_io;
        Request request {atPath ? Op::pathStat : Op::descriptorStat, 0, 0};
        return command (request) == 0 && move (&info, sizeof info, false);
    }
    int read (void* data, int size, std::int64_t offset)
    {
        if (size <= 0) return 0;
        device_io::Request request {device_io::Op::read, std::min (size, device_io::chunk), offset};
        const int n = command (request);
        if (n > request.size)
        {
            broken = true; // Unknown payload length cannot leave the stream aligned.
            return -1;
        }
        return n >= 0 && move (data, static_cast<size_t> (n), false) ? n : -1;
    }

private:
    bool move (void* data, size_t size, bool send)
    {
        if (broken || socket < 0) return false;
        broken = !device_io::transfer (socket, data, size, send, [&] {
            return !cancelled() && Clock::now() < deadline;
        });
        return !broken;
    }
    int command (device_io::Request& request)
    {
        int result = -1;
        return move (&request, sizeof request, true) && move (&result, sizeof result, false) ? result : -1;
    }
    inline static thread_local DeviceIO* current = nullptr;
    const juce::File source;
    const Clock::time_point deadline;
    const std::atomic<bool>& shutdownRequested;
    const std::atomic<std::uint64_t>* retiredGeneration;
    const std::uint64_t generation;
    bool cancelled() const noexcept
    { return shutdownRequested.load() || (retiredGeneration && retiredGeneration->load() == generation); }
    int socket = -1;
    bool broken = false;
    void* process = nullptr;
};
}
#endif
