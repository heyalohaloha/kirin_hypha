#pragma once
#include "ReferenceControllerTestAccess.h"
#include "../src/reference_audition/ReferenceObservationTestHook.h"

// macOS refuses the song of one role, confirmed or only at the last look, and that role is pressed while another role
// sounds a song of its own: the press starts nothing, takes nothing away, and the reason is said beside what sounds.
// `soundsA` renders one more block and says whether every sample of it is a DAW input that is not silence.
template <typename StillSounds, typename ReadAgain, typename SoundsA>
inline void verifyRefusedPressBesideSound (ref::ReferenceComparisonController& controller, int pressed, const StillSounds& stillSounds,
                                           const ReadAgain& readAgain, const SoundsA& soundsA)
{
    {
        // One look has one of three answers, also when the refusal is confirmed after the last look had been told so.
        using Authority = ref::revision_detail::Authority;
        Authority look;
        require (look.begin() == Authority::Begin::may, "a readable song may begin");
        look.lookRefused.store (true);
        require (look.begin() == Authority::Begin::wait && look.mayNotBegin() && ! look.refusedNow(), "refused at the last look only: wait for the next");
        look.confirmUnavailable (ref::sourceReadBlocked);
        require (look.begin() == Authority::Begin::refused, "confirmed: an answer, not a wait");
        look.lookRefused.store (false);
        require (look.begin() == Authority::Begin::refused && look.mayNotBegin(), "confirmed is confirmed whatever the last look says");
    }
    auto song = hypha::tests::reference_control::roleFor (controller, { pressed }).visualBinding().source;
    auto& looks = ref::revision_detail::service();
    // The file itself can be read here: a look of the monitor's own would say so and end the refusal set below.
    require (song != nullptr && looks.deferMonitorForTest (*song), "no look at the pressed song is under way");
    auto authority = looks.watch (*song);
    for (const bool confirmed : { false, true })
    {
        if (confirmed) authority->confirmUnavailable (ref::sourceReadBlocked);
        else authority->lookRefused.store (true, std::memory_order_release);
        const bool started = controller.requestAudition (pressed, -14.0, -2.0);
        const auto told = controller.snapshot().refusedAside;
        if (started || told.slot != pressed || told.blind || told.reasonCode != ref::sourceReadBlocked)
            std::cerr << "refused press beside: confirmed=" << confirmed << " started=" << started << " slot=" << told.slot
                      << " reason=" << told.reasonCode << " held=" << controller.auditionHeld() << '\n';
        require (! started && told.slot == pressed && ! told.blind && told.reasonCode == ref::sourceReadBlocked,
                 "a refused press starts nothing and is answered beside what sounds");
        require (stillSounds(), "what sounds goes on at its own gain");
        authority->lookRefused.store (false, std::memory_order_release);
        authority->unavailable.store (0, std::memory_order_release);
        controller.serviceRefusals();
        require (controller.snapshot().refusedAside.slot == 0 && stillSounds(), "the answer ends with the refusal; the sound does not");
    }
    // The refusal comes while the press is being prepared. Just before the role takes the output over, what sounds goes
    // on; just after, the role had begun, and it ends like one that is refused while it plays: A, with the reason.
    looks.pollMonitorForTest (*song);
    readAgain(); // a confirmed refusal has the song prepared anew: another source, with a mark of its own
    song = hypha::tests::reference_control::roleFor (controller, { pressed }).visualBinding().source;
    require (song != nullptr && looks.deferMonitorForTest (*song), "no look at the song that was prepared anew is under way");
    authority = looks.watch (*song);
    static std::atomic<bool>* look; static bool afterwards; static int reached;
    look = const_cast<std::atomic<bool>*> (&authority->lookRefused);
    const auto hook = [] (bool taken) { if (taken == afterwards) { look->store (true, std::memory_order_release); ++reached; } };
    for (const bool late : { false, true })
    {
        afterwards = late; reached = 0;
        ref::referenceTakeOverTestHook.store (hook, std::memory_order_release);
        const bool started = controller.requestAudition (pressed, -14.0, -2.0);
        ref::referenceTakeOverTestHook.store (nullptr, std::memory_order_release);
        const auto state = controller.snapshot();
        if (started || (late ? state.pendingAudition : state.refusedAside).slot != pressed)
            std::cerr << "refused while it starts: late=" << late << " started=" << started << " aside=" << state.refusedAside.slot
                      << " pending=" << state.pendingAudition.slot << " held=" << controller.auditionHeld() << '\n';
        require (! started && reached == 1, "a press whose song is refused while it starts does not play");
        if (late)
        {
            require (state.refusedAside.slot == 0 && state.pendingAudition.slot == pressed && state.pendingAudition.reasonCode == ref::sourceReadBlocked
                         && ! controller.auditionHeld(), "it had taken the output over: A, with the reason");
            // What the last block really carried, not only what is chosen: the fade has ended and A is back.
            for (int block = 0; block < 20 && controller.outputSlot() != 0; ++block) stillSounds();
            require (controller.outputSlot() == 0 && controller.snapshot().audibleComparisonSlot == 0 && soundsA(), "and A is what sounds");
        }
        else
            require (state.refusedAside.slot == pressed && state.refusedAside.reasonCode == ref::sourceReadBlocked && stillSounds(),
                     "it had taken nothing over: what sounds goes on, and the reason is said beside it");
        look->store (false, std::memory_order_release);
        controller.serviceRefusals();
        if (late) continue;
        // The start fails for a reason of its own before its last look, and the refusal comes then: still nothing is let go.
        static hypha::tests::reference_control::Runtime* role; static std::int64_t at;
        role = &hypha::tests::reference_control::roleFor (controller, { pressed });
        at = hypha::tests::reference_control::hostPositionFor (*role, {}); reached = 0;
        ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step)
        {
            using Step = ref::ReferencePressStep;
            if (step == Step::roleStarts) { role->observeTransport (at, true, false); ++reached; }
            if (step == Step::roleDidNotStart) { ++reached; role->observeTransport (at, true, true); look->store (true, std::memory_order_release); }
        }, std::memory_order_release);
        const bool began = controller.requestAudition (pressed, -14.0, -2.0);
        ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
        const auto told = controller.snapshot().refusedAside;
        look->store (false, std::memory_order_release);
        require (reached == 2 && ! began && told.slot == pressed && told.reasonCode == ref::sourceReadBlocked && stillSounds(),
                 "a start that was not ready and is refused by then leaves what sounds alone");
        controller.serviceRefusals();
    }
    looks.pollMonitorForTest (*song);
}
