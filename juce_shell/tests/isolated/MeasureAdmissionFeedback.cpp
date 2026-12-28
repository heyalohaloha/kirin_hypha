#include "../../src/signal/MeasureAdmissionFeedback.h"
#include "../../src/signal/ProductWaitCause.h"
#include "../../src/OutputOwnership.h"
#include "../../src/signal/ProductContinuedList.h"
#include "../../src/signal/ProductIdentityRead.h"
#include <cassert>
#include <cstring>
namespace { std::uint32_t nameState = 0; }
extern "C" std::uint32_t kirin_hypha_signal_identity_read (KirinHypha*, char* project, char* instance)
{
    if (nameState == 1) { std::strcpy (project, "project"); std::strcpy (instance, "post"); }
    return nameState;
}
using namespace hypha::signal_product;
int main()
{
    assert (stoppedAdmissionFeedback ("BLOCKED REAPER NO RECENT PROCESSING", "BLOCKED REAPER DEVICE BUFFER")
            == "BLOCKED REAPER NO RECENT PROCESSING");
    for (const auto* code : { "BLOCKED SONAR DEVICE BUFFER", "BLOCKED STUDIO PRO DEVICE BUFFER",
                              "BLOCKED CUBASE GEOMETRY ONLY", "BLOCKED AAX PLAYBACK ENGINE", "BLOCKED AU LOGIC BUFFER" })
        assert (stoppedAdmissionFeedback ({}, code) == code);
    assert (stoppedAdmissionFeedback ({}, "STARTED") == "BLOCKED ADMISSION");
    assert (stoppedAdmissionFeedback ({}, "") == "BLOCKED ADMISSION");
    assert (std::string_view (stoppedRegistryFeedback ("PAIR_MISSING_OR_BUSY")) == "BLOCKED PRE UNAVAILABLE");
    assert (std::string_view (stoppedRegistryFeedback ("PAIR_PRE_ABSENT")) == "BLOCKED PRE NOT RUNNING");
    assert (std::string_view (stoppedRegistryFeedback ("PAIR_DUPLICATE_POST")) == "BLOCKED AMBIGUOUS PAIR");
    assert (std::string_view (stoppedRegistryFeedback ("TOO_MANY_MUTED")) == "BLOCKED MUTES LEFT");
    // The end of a run says it until the registry knows better.
    assert (mutesLeft ("TOO_MANY_MUTED", false) && mutesLeft ("", true));
    assert (! mutesLeft ("", false) && ! mutesLeft ("ROUTE", true));
    assert (std::string_view (stoppedRegistryFeedback ("HOST_FORMAT_OR_IDENTITY")) == "BLOCKED IDENTITY");
    assert (std::string_view (stoppedRegistryFeedback ("unobserved")) == "BLOCKED ADMISSION");

    // The first cause of a withdrawal is kept, with its number, until read once.
    using wait_cause::Cause;
    wait_cause::Latch latch;
    assert (latch.take().cause == Cause::none);
    latch.note (Cause::none);
    latch.note (Cause::evidenceStale, 812);
    latch.note (Cause::renderClock, 3);
    const auto first = latch.take();
    assert (first.cause == Cause::evidenceStale && first.ms == 812);
    assert (latch.take().cause == Cause::none);
    assert (std::string_view (wait_cause::word (Cause::evidenceStale)) == "evidence_stale");
    assert (wait_cause::ageMs (1500000000, 1000000000) == 500 && wait_cause::ageMs (5, 0) == 0);

    // Our own muted test output is not named as audition, recording or render.
    namespace out = hypha::output_owner;
    assert (std::string_view (out::outputBlockCode (out::bit (out::State::signalMeasure))) == "BLOCKED SIGNAL OUTPUT");
    assert (std::string_view (out::outputBlockCode (out::bit (out::State::record))) == "BLOCKED OUTPUT");
    assert (std::string_view (out::outputBlockCode (out::bit (out::State::record) | out::bit (out::State::signalMeasure)))
            == "BLOCKED OUTPUT");

    // A loaded message thread (service ticks 500 to 950 ms apart, a busy lock now
    // and then) must not expire the evidence or restart the readiness observation.
    constexpr std::uint64_t ms = 1000000;
    ReadGrace grace;
    std::uint64_t now = 1000 * ms, evidence = now;
    assert (grace.passes (now, true, false));
    for (int i = 0; i < 100; ++i)
    {
        const auto previous = now;
        now += (i % 2 ? 500 : 950) * ms;
        assert (! evidenceExpired (now, evidence) && ! readinessRestarts (now, previous));
        if (i % 5 == 4) assert (! grace.passes (now, false, true)); // busy: keep the pair
        else { assert (grace.passes (now, true, false)); evidence = now; }
    }
    // A broken condition passes through at once; a long silence also ends the wait.
    assert (grace.passes (now, true, false) && grace.passes (now + ms, false, false));
    assert (grace.passes (now + 2 * ms, false, true)); // nothing to keep after a real break
    // Two seconds of failed reads end the wait, not two seconds without a tick:
    // the first tick after a stalled DAW window gets its chance to read.
    assert (grace.passes (now, true, false) && ! grace.passes (now + 5000 * ms, false, true));
    assert (! grace.passes (now + 6999 * ms, false, true) && grace.passes (now + 7000 * ms, false, true));
    assert (grace.passes (now, true, false) && ! grace.passes (now + 9000 * ms, false, true)
            && grace.passes (now + 10000 * ms, false, true)); // never past the in-flight limit
    assert (grace.passes (now, true, false) && ! grace.passes (now + 3000 * ms, false, true)
            && grace.passes (now + 3100 * ms, false, false)); // a real break still passes at once
    assert (evidenceExpired (now + 2000 * ms, now) && evidenceExpired (now, 0));

    // Sonar, 2026-12-27: a second POST without a buffer choice is never measurable itself, but
    // it is named on every ordinary tick. One busy tick keeps it; two seconds of them do not.
    assert (readForGrace (true, false, false) && readForGrace (true, true, true));
    assert (readForGrace (false, true, false) && ! readForGrace (false, true, true) && ! readForGrace (false, false, false));
    ReadGrace beside;
    const auto tick = [&] (std::uint64_t at, bool named, bool busy) { return beside.passes (at, readForGrace (false, named, busy), busy); };
    assert (tick (now, true, false) && ! tick (now + 255 * ms, false, true) && tick (now + 510 * ms, true, false));
    assert (! tick (now + 765 * ms, true, true) && ! tick (now + 2700 * ms, false, true) && tick (now + 2765 * ms, false, true));
    assert (tick (now + 3000 * ms, true, false) && tick (now + 3255 * ms, false, false)); // its name is really gone

    // A tick on the registered name: a change it saw goes through at once, but only a name that is
    // read itself keeps the endpoint. Two seconds of lent names let it go.
    using Turn = ReadGrace::Turn;
    ReadGrace lender;
    assert (lender.turn (now, false, true, false, false) == Turn::go);
    assert (lender.turn (now + 100 * ms, false, true, false, true) == Turn::go);   // no buffer either: served, on loan
    assert (lender.turn (now + 200 * ms, false, true, true, true) == Turn::wait);  // all the same, name still in use
    assert (lender.turn (now + 2099 * ms, false, true, false, true) == Turn::go);
    assert (lender.turn (now + 2100 * ms, false, true, false, true) == Turn::drop);
    assert (lender.turn (now + 2200 * ms, true, true, false, false) == Turn::go);  // read whole again
    assert (lender.turn (now + 2300 * ms, false, true, true, true) == Turn::wait);
    assert (lender.turn (now + 4299 * ms, false, true, true, true) == Turn::wait);
    assert (lender.turn (now + 4300 * ms, false, true, true, true) == Turn::drop); // both readings in use for two seconds

    // The name is read twice in one tick. In use: the first reading stands. Gone: both go.
    struct Named { char project[65] {}, instance[65] {}; } twice;
    std::strcpy (twice.project, "first"); std::strcpy (twice.instance, "first");
    auto* const engine = reinterpret_cast<KirinHypha*> (&twice);
    bool inUse = false;
    nameState = 2; assert (! rereadSignalIdentity (engine, true, twice, inUse) && inUse && ! std::strcmp (twice.project, "first"));
    assert (! rereadSignalIdentity (nullptr, false, twice, inUse) && inUse && ! std::strcmp (twice.instance, "first"));
    // The confirmed buffer was in use earlier in this tick: a name that reads well keeps that wait.
    nameState = 1; assert (rereadSignalIdentity (engine, true, twice, inUse) && inUse && ! std::strcmp (twice.instance, "post"));
    nameState = 0; assert (! rereadSignalIdentity (engine, true, twice, inUse) && ! inUse && ! twice.project[0] && ! twice.instance[0]);

    // REAPER, 2026-12-23: the window stopped for 2003 ms in the middle of a take.
    InFlightRun flight;
    const auto cut = [&] (std::uint64_t run, std::uint64_t age, std::uint64_t at) {
        return evidenceExpired (at + age * ms, at, flight.grace (run));
    };
    // An offer that waits for its press outlives the stall too (REAPER 07:32: the user
    // was sent from -14 dBFS back to -60 dBFS), but it may not start on old evidence.
    assert (! cut (320, 2003, now) && ! cut (320, 9999, now) && cut (320, 10000, now));
    assert (! flight.sounding (320) && ! flight.sounding (0));
    flight.rendered (320, false);
    assert (! flight.sounding (320)); // a passive block is not a test signal
    flight.rendered (320, true);
    assert (flight.sounding (320) && ! cut (320, 9999, now) && cut (320, 10000, now));
    assert (! flight.sounding (323)); // the next take needs its own fresh evidence
    assert (cut (0, 2003, now));    // no lease, no extension
    assert (evidenceExpired (now, 0, flight.grace (320))); // withdrawn evidence ends it at once
    assert (readinessRestarts (now + 2000 * ms, now) && readinessRestarts (now - 1, now));

    // Sonar, 2026-12-27: two ticks between the 14th and the 15th item owned no take.
    ContinuedList list;
    assert (! list.holds (640, false, false, now)); // nobody continued a list
    list.accepted (640, now);
    assert (list.holds (640, false, false, now + 22 * ms)); // before the first item owns a take
    assert (list.holds (640, true, false, now + 3000 * ms));
    assert (list.holds (640, false, false, now + 3022 * ms) && list.holds (640, false, false, now + 3044 * ms));
    assert (list.holds (640, true, false, now + 3066 * ms));
    assert (! list.holds (640, false, true, now + 6000 * ms)); // stopped, finished or saved: judged again
    assert (! list.holds (640, true, false, now + 6022 * ms)); // until the next accepted press
    list.accepted (640, now);
    assert (! list.holds (674, true, false, now + ms)); // another list
    list.accepted (640, now);
    assert (! list.holds (640, false, false, now + 10000 * ms)); // no take for that long is no gap between items
}
