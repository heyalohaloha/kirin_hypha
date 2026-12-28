#pragma once

#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
 #include <atomic>
namespace hypha::reference_audition
{
using ReferenceObservationTestHook = void (*) (const void*);
inline std::atomic<ReferenceObservationTestHook> referenceObservationTestHook { nullptr };
inline void afterReferencePositionForTest (const void* owner)
{
    if (const auto hook = referenceObservationTestHook.load (std::memory_order_acquire)) hook (owner);
}
// A press about to take the output over (false), and just after the other roles were let go for it (true).
inline std::atomic<void (*) (bool taken)> referenceTakeOverTestHook { nullptr };
inline void atReferenceTakeOverForTest (bool taken)
{
    if (const auto hook = referenceTakeOverTestHook.load (std::memory_order_acquire)) hook (taken);
}
// Between two looks of one press, where a refusal may come or go unseen.
enum class ReferencePressStep { waitedLooked, firstLooked, pressLooks, pressLooked, queueLooks, queueLooked, roleStarts, roleDidNotStart, turnedAway, blindLooks, blindLooked, blindBegan };
inline std::atomic<void (*) (ReferencePressStep)> referencePressStepTestHook { nullptr };
inline void atReferencePressStepForTest (ReferencePressStep step)
{
    if (const auto hook = referencePressStepTestHook.load (std::memory_order_acquire)) hook (step);
}
}
 #define KIRIN_REFERENCE_PRESS_STEP_FOR_TEST(step) \
     ::hypha::reference_audition::atReferencePressStepForTest(::hypha::reference_audition::ReferencePressStep::step)
 #define KIRIN_REFERENCE_TAKE_OVER_FOR_TEST(taken) ::hypha::reference_audition::atReferenceTakeOverForTest(taken)
 #define KIRIN_REFERENCE_POSITION_FOR_TEST(owner) ::hypha::reference_audition::afterReferencePositionForTest(owner)
#else
 #define KIRIN_REFERENCE_PRESS_STEP_FOR_TEST(step) ((void) 0)
 #define KIRIN_REFERENCE_TAKE_OVER_FOR_TEST(taken) ((void) 0)
 #define KIRIN_REFERENCE_POSITION_FOR_TEST(owner) ((void) 0)
#endif
