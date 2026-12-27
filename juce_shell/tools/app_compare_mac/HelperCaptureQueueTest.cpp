#include "HelperCaptureQueue.h"

#if defined(__APPLE__)
#include "TapShutdown.h"
#include <sys/wait.h>
#endif
#include <cstdio>
#include <thread>
#include <vector>

// Bounded handover from the HAL callback to the AppKit sender. No device,
// permission or process is used; the sender stall is a held consumer turn.
namespace
{
using namespace hypha::app_compare::mac;
int failures = 0;
void check(bool ok, const char* what)
{
    if (! ok) { ++failures; std::printf("FAIL %s\n", what); }
}

bool pushValue(HelperCaptureQueue<>& queue, float value, std::uint32_t frames, std::uint64_t ticks)
{
    std::vector<float> pcm(frames * 2u, value);
    return queue.push({48000, 2}, pcm.data(), frames, ticks);
}

void stalledSenderKeepsEveryBlock()
{
    HelperCaptureQueue<> queue;
    check(! pushValue(queue, 1.0f, 512, 1), "no storage before prepare");
    check(queue.prepare() && queue.prepare(), "prepare is repeatable");
    check(queue.front() == nullptr && ! queue.hasCaptured(), "starts empty");
    // 600 ms of 512-frame periods at 48 kHz: the four-slot queue ended at 43 ms.
    constexpr std::uint64_t periods = 57;
    for (std::uint64_t i = 1; i <= periods; ++i)
        check(pushValue(queue, static_cast<float>(i), 512, i), "stalled period is held");
    for (std::uint64_t i = 1; i <= periods; ++i)
    {
        const auto* block = queue.front();
        check(block && block->ticks == i && block->frames == 512
              && block->pcm[0] == static_cast<float>(i) && block->pcm[1023] == static_cast<float>(i),
              "order and sound are kept");
        queue.pop();
    }
    check(queue.front() == nullptr && queue.hasCaptured(), "drained");
}

void fullQueueRefusesInsteadOfOverwriting()
{
    HelperCaptureQueue<> queue;
    check(queue.prepare(), "prepare");
    for (std::uint32_t i = 0; i < HelperCaptureQueue<>::slots / 64; ++i)
        check(pushValue(queue, 0.5f, 64, i + 1), "fills");
    check(! pushValue(queue, 0.9f, 64, 999), "full is refused");
    check(queue.front()->ticks == 1, "oldest is untouched");
    queue.pop();
    check(pushValue(queue, 0.9f, 64, 1000) && ! pushValue(queue, 0.9f, 64, 1001), "one freed slot takes one");
    queue.clearQuiescent();
    check(queue.front() == nullptr, "clear drops everything");
}

void badInputIsNeverHeld()
{
    HelperCaptureQueue<> queue;
    check(queue.prepare(), "prepare");
    std::vector<float> pcm(HelperCaptureQueue<>::maxFrames * 2u, 0.25f);
    check(! queue.push({48000, 2}, nullptr, 64, 1), "null sound");
    check(! queue.push({48000, 2}, pcm.data(), 0, 1), "no frames");
    check(! queue.push({48000, 2}, pcm.data(), HelperCaptureQueue<>::maxFrames + 1, 1), "too many frames");
    check(! queue.push({48000, 3}, pcm.data(), 64, 1), "more than two channels");
    check(queue.front() == nullptr && ! queue.hasCaptured(), "nothing was written");
    check(queue.push({96000, 2}, pcm.data(), HelperCaptureQueue<>::maxFrames, 2), "largest block");
    check(queue.push({44100, 1}, pcm.data(), 64, 3), "mono");
}

void concurrentHandoverIsExact()
{
    HelperCaptureQueue<> queue;
    check(queue.prepare(), "prepare");
    constexpr std::uint64_t total = 60000;
    std::thread producer([&] {
        for (std::uint64_t i = 1; i <= total;)
        {
            const float pcm[4] {static_cast<float>(i % 4096), 0.0f, 0.0f, static_cast<float>(i % 4096)};
            if (queue.push({48000, 2}, pcm, 2, i)) ++i;
            else std::this_thread::yield();
        }
    });
    std::uint64_t expected = 1;
    bool exact = true;
    while (expected <= total)
    {
        const auto* block = queue.front();
        if (block == nullptr) { std::this_thread::yield(); continue; }
        exact = exact && block->ticks == expected && block->pcm[0] == static_cast<float>(expected % 4096)
            && block->pcm[3] == static_cast<float>(expected % 4096);
        queue.pop();
        ++expected;
    }
    producer.join();
    check(exact && queue.front() == nullptr, "no loss, repeat or tear");
}
}

int main()
{
    {
        HelperCaptureQueue<> q;
        float pcm[128] {};
        check(q.prepare(), "prepare 96k");
        for (unsigned i=0; i<1050; ++i)
            if (!q.push({96000,2},pcm,64,i+1)) { check(false,"700ms at 96k/64"); break; }
        std::printf("queue upper bound %zu bytes\n", q.allocation + sizeof q);
    }
   #if defined(__APPLE__)
    const auto child = fork();
    if (child == 0)
    {
        TapShutdown fence;
        if (fence.stop(true, []{return false;})) _exit(1);
        requireTapFence(fence.stop(false, []{return true;}));
        _exit(2);
    }
    int status = 0;
    check(child > 0 && waitpid(child,&status,0) == child && WIFEXITED(status)
          && WEXITSTATUS(status) == 70, "destroy failed in service: retirement exits before clear");
   #endif
    stalledSenderKeepsEveryBlock();
    fullQueueRefusesInsteadOfOverwriting();
    badInputIsNeverHeld();
    concurrentHandoverIsExact();
    if (failures == 0) std::printf("APP helper capture queue: stall, full, input and concurrent handover ok\n");
    return failures == 0 ? 0 : 1;
}
