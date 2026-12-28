#pragma once
// B と C を callback の合間に切り替える試験と、別の thread から並行に切り替える試験の補助
// （testReferenceComparisons）。完了の知らせは library の events に Kirin OS が読む形で残る。
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <exception>

namespace hypha::tests
{
inline int referenceAuditionCompletions (const juce::File& root)
{
    int count = 0;
    for (const auto& file : root.getChildFile ("library/events").findChildFiles (juce::File::findFiles, true, "*.json"))
        if (juce::JSON::parse (file)["event_type"].toString() == "audition_completed") ++count;
    return count;
}

struct ConcurrentSwitching { int actualABlocks = 0, refusedSelections = 0; };

// A second thread switches C, B, C, ... (100 commands, ending with B) while 200 callbacks run.
// `block` returns false when the callback output A; `checkBlock` checks each callback's samples.
inline ConcurrentSwitching switchConcurrently (const std::function<bool()>& selectC,
                                               const std::function<bool()>& selectB,
                                               const std::function<bool()>& block,
                                               const std::function<void()>& checkBlock)
{
    // Release the two threads together for each C/B choice and two blocks.
    // Do not serialize the audio callbacks with selection, or depend on a millisecond nap.
    struct Rounds {
        std::mutex mutex;
        std::condition_variable changed;
        unsigned arrived = 0, generation = 0;
        bool cancelled = false;
        bool meet() {
            std::unique_lock<std::mutex> lock(mutex);
            if (cancelled) return false;
            const auto previous = generation;
            if (++arrived == 2) { arrived = 0; ++generation; changed.notify_all(); return true; }
            changed.wait(lock, [&] { return cancelled || generation != previous; });
            return !cancelled;
        }
        void cancel() { std::lock_guard<std::mutex> lock(mutex); cancelled = true; changed.notify_all(); }
    } rounds;
    std::atomic<int> refused { 0 };
    std::exception_ptr selectorError;
    std::thread switches ([&] {
        try {
            for (int i = 0; i < 100 && rounds.meet(); ++i)
                if (! ((i & 1) == 0 ? selectC() : selectB())) refused.fetch_add (1);
        } catch (...) { selectorError = std::current_exception(); rounds.cancel(); }
    });
    ConcurrentSwitching result;
    try {
        for (int i = 0; i < 100 && rounds.meet(); ++i)
            for (int j = 0; j < 2; ++j) { if (!block()) ++result.actualABlocks; checkBlock(); }
    } catch (...) { rounds.cancel(); switches.join(); throw; }
    switches.join();
    if (selectorError) std::rethrow_exception(selectorError);
    result.refusedSelections = refused.load();
    return result;
}
}
