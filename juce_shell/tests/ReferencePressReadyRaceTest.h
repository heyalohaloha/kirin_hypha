#pragma once
// Included by reference_pending_audition_test.cpp, after its fixtures and access helpers.

// The page worker holds its reader lock while the press looks, and lets go right after the press was turned away.
// The next look finds V ready, so nothing makes it wait. One press must still start V, without a second press.
struct PressReadyRace
{
    juce::WaitableEvent begin, held, leave, left;
    bool met = false;
    static inline PressReadyRace* active = nullptr;
    static void at (ref::ReferencePressStep step)
    {
        if (active == nullptr) return;
        if (step == ref::ReferencePressStep::pressLooked && ! active->met)
        { active->begin.signal(); active->met = active->held.wait (30000); }
        else if (step == ref::ReferencePressStep::turnedAway) { active->leave.signal(); active->left.wait (30000); }
    }
};

static void verifyPressMeetsReadiness (ref::ReferenceComparisonController& controller, const WholeSongFixture& fixture,
                                       int& cursor, WholeSongInputClock& clock)
{
    namespace control = hypha::tests::reference_control;
    controller.selectA();
    require (clock.waitFor (controller, fixture, cursor, [] (const auto& s)
        { return s.versionReady && s.transportPlaying && s.audibleComparisonSlot == 0; }, 2, 15), "V is ready while A plays");
    auto& reader = control::readerLockFor (control::currentPagesFor (control::roleFor (controller, {1}), {}), {});
    PressReadyRace race;
    std::thread worker ([&]
    {
        if (! race.begin.wait (30000)) return;
        { const juce::ScopedLock lock (reader); race.held.signal(); race.leave.wait (30000); }
        race.left.signal();
    });
    PressReadyRace::active = &race;
    ref::referencePressStepTestHook.store (&PressReadyRace::at, std::memory_order_release);
    const bool taken = controller.requestAudition (1, -14, -2);
    ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
    PressReadyRace::active = nullptr;
    race.begin.signal(); race.leave.signal(); worker.join();
    require (race.met, "the page worker held its reader through the press's look");
    require (taken && controller.snapshot().audibleComparisonSlot == 1,
        "one press starts V when it comes to be ready between two looks");
    controller.selectA();
    std::cout << "V press meets readiness: PASS" << std::endl;
}
