#pragma once
#include "CandidateProductHost.h"
#include "CandidateChainHost.h"
#include <chrono>
#include <memory>
#include <thread>

namespace hypha::tests
{
// Another pair of the same project: a real second POST with its own PRE. Its POST runs after the
// first POST; its PRE does too, unless it reads the same input as PRE1 to use the same PRE2.
struct CandidateOtherPair
{
    using P = KirinHyphaProcessorBase;
    std::unique_ptr<P> pre = std::make_unique<P> (P::Role::Pre), post = std::make_unique<P> (P::Role::Post);
    template<class Host, class Require> CandidateOtherPair (Host& host, Require require, bool beforePre2 = false)
    {
        for (auto* processor : { pre.get(), post.get() })
        {
            auto layout = processor->getBusesLayout();
            const auto set = host.channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            layout.inputBuses.set (0, set); layout.outputBuses.set (0, set);
            require (processor->setBusesLayout (layout), "the other pair negotiates the host layout");
            const bool beforeChain = beforePre2 && processor == pre.get();
            processor->setPlayHead (&host.clocks[beforeChain ? 0 : 2]);
            prepareFixtureProcessor (*processor, host.sampleRate, host.block);
            LiveTimingFixtureAccess::enableFixtureWrites (*processor);
            (beforeChain ? host.sourcePassengers : host.passengers).push_back (processor);
        }
        host.render (40, false, false);
        for (auto* processor : { pre.get(), post.get() })
        { awaitAnalysisInput (*processor); awaitAnalysisExchange (*processor, true); }
        // PRE announces itself from its IO worker, on that thread's own schedule.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (30);
        bool paired = false;
        while (!paired && std::chrono::steady_clock::now() < deadline)
        {
            paired = post->setPairCandidate (pre->instanceId(), "Other");
            if (!paired)
            {
                host.render (1, false, false);
                std::this_thread::sleep_for (std::chrono::milliseconds (100));
            }
        }
        require (paired, "the other POST pairs");
    }
    ~CandidateOtherPair() { for (auto* processor : { pre.get(), post.get() }) processor->releaseResources(); }
};
}
