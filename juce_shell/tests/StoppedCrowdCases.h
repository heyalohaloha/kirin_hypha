#pragma once
#include <memory>
#include <string>
#include <vector>
// Included by StoppedMeasurementScope.h after StoppedStallCases.h.

// A large session: as many PRE and POST pairs as the process admits, all ready and none of
// them pressed but one. That one must still go on from take to take (audit 123): its next
// take needs a place of its own, and no waiting pair may hold the last ones.
inline void verifyCrowdedSessionKeepsMeasuring (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    const auto base = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    const auto project = [] (int n) {
        return "2f1c2a4e-bbbb-4c8e-9d2b-0a1b2c3d" + juce::String::toHexString (0x5000 + n).paddedLeft ('0', 4);
    };
    StalledEndpoints first (base, project (0).toRawUTF8());
    std::vector<std::unique_ptr<StalledEndpoints>> guests;
    constexpr int admitted = 64;
    for (int n = 1; n <= admitted; ++n) // one more than there is room for
        guests.push_back (std::make_unique<StalledEndpoints> (base, project (n).toRawUTF8(), false, &first.clock));
    const auto round = [&] (int i) {
        if (i % 5 == 0) { for (auto& g : guests) g->tick(); first.tick(); }
        for (auto& g : guests) g->block (false);
        first.block();
    };
    const auto offers = [&] {
        int ready = 0;
        for (auto& g : guests) ready += g->post.currentActionGeneration() != 0;
        return ready;
    };
    for (int i = 0; i < 60; ++i) round (i);
    require (offers() == admitted - 1, "the process admits 64 pairs, and the next one is refused");
    first.through = true;
    for (int i = 0; i < 110; ++i) round (i);
    first.untilPressable (round);
    require (first.wasReady && first.pressOnceReady (1), "one of 64 pairs starts AUTO");
    Word previous = 0, sequence = 1;
    int results = 0;
    // The other pairs cannot turn the second offer into a one-press run.
    for (int i = 0; i < 8000 && results < 3; ++i)
    {
        stoppedRealTime();
        round (i);
        if (results == 0 && i % 5 == 0 && first.pressOnceReady (sequence + 1)) ++sequence;
        NativeResult receipt {};
        if (first.post.takeResult (receipt) && receipt.run && receipt.run != previous)
        {
            previous = receipt.run;
            ++results;
        }
    }
    std::cout << "Crowded session: " << results << " results beside " << offers() << " waiting pairs" << std::endl;
    require (sequence == 2, "two presses with every other place occupied");
    require (results >= 3, "a started measurement goes on while every other place is taken");
    require (offers() == admitted - 1, "the waiting pairs keep their offers");
    (void) first.post.releaseOutput();
}
