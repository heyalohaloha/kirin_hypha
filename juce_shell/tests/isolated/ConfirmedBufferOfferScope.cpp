#include "signal/ConfirmedBufferOfferScope.h"
#include "signal/PassiveObservation.h"
#include "signal/ProductEvidenceGrace.h"
#include "signal/ProductIdentityRead.h"
#include "signal/ProductSignalApi.h"
#include <cassert>
#include <cstdio>
using namespace hypha::signal_product;
using namespace hypha::signal_product::confirmed_buffer;
namespace
{
NativeBlockFacts stopped (Word tick, std::int64_t render, Word prepare = 12)
{
    NativeBlockFacts f {};
    f.tick = tick; f.render = render; f.prepare = prepare; f.frames = 480; f.rate = 48000;
    f.channels = 2; f.precision = 32; f.wrapper = 2; f.source = 1; f.positionValid = 1;
    f.transport = 1; f.recording = 1;
    return f;
}
OfferScope offered (const HostEvidence& h)
{
    OfferScope a {};
    auto& r = a.request;
    std::strcpy (r.project, "project"); std::strcpy (r.instance, "post"); std::strcpy (r.executable, "Cubase16");
    r.prepare = h.prepare; r.rate = h.rate; r.pid = 41; r.wrapper = h.wrapper; r.post = 1; r.windows = 1; r.now = 100;
    a.clockEpoch = h.clockEpoch;
    return a;
}
bool chosen (const PassiveObservation& passive, const OfferScope& offer, Word now)
{
    HostEvidence h {};
    (void) passive.read (h, now);
    return stillOffered (offer, h.prepare, h.rate, h.wrapper);
}
}
int main()
{
    // 441 cannot produce 480-sample blocks: asked once, then the same choice stands.
    // The confirmed buffer is unreadable for one tick (a busy lock): nothing changes.
    // Unreadable for 2.5 s in a row: the tick passes on as a lost condition at 2 s,
    // and the user's choice itself is still the same preparation afterwards.
    {
        constexpr Word ms = 1000000;
        ReadGrace grace;
        Book book;
        auto asked = offered (HostEvidence {}).request;
        asked.prepare = 12; asked.rate = 48000; asked.wrapper = 2; asked.frames = 480; asked.now = 1000 * ms;
        assert (book.confirm (asked));
        Word identity = 0;
        assert (book.read (asked, identity) == 480);
        const auto first = identity;
        assert (grace.passes (1000 * ms, true, false));
        assert (! grace.passes (1033 * ms, false, true));
        assert (grace.passes (1066 * ms, true, false));
        for (Word at = 1099; at < 3066; at += 33) assert (! grace.passes (at * ms, false, true));
        assert (grace.passes (3566 * ms, false, true));
        asked.now = 3566 * ms;
        assert (book.read (asked, identity) == 480 && identity == first);
    }
    {
        // The buffer was not read: a PRE whose name was in use, and a master that was already
        // waiting, keep waiting. A lent name alone waits on any endpoint but the master.
        static_assert (busyWithoutBuffer (true, false, false) && busyWithoutBuffer (true, true, false));
        static_assert (busyWithoutBuffer (false, true, true) && ! busyWithoutBuffer (false, true, false));
        static_assert (! busyWithoutBuffer (false, false, true));
        struct { char instance[8]; } named { "post" }, gone { "" };
        assert (stillLent (true, false, named) && ! stillLent (true, true, named));
        assert (! stillLent (true, false, gone) && ! stillLent (false, false, named));
    }
    {
        // Only the name may be waited for. A master muted in the same tick (route 2 to 0), a new
        // format or a new preparation was read, so the wait does not cover it. A new callback size
        // beside a measuring pair is waited for, as its registration is kept; the master's is not.
        EndpointIdentity was {};
        was.post = true; was.route = 2; was.topology = 7;
        was.host.prepare = 3; was.host.clockEpoch = 4; was.host.deviceIdentity = 5; was.host.rate = 48000; was.host.buffer = 512;
        auto next = was;
        next.project[0] = 'p'; next.instance[0] = 'i';
        assert (sameButName (was, next));
        const auto changed = [&] (auto edit) { auto moved = next; edit (moved); return ! sameButName (was, moved); };
        assert (changed ([] (auto& e) { e.route = 0; }) && changed ([] (auto& e) { e.topology = 8; }));
        assert (changed ([] (auto& e) { e.host.rate = 44100; }) && changed ([] (auto& e) { e.host.buffer = 256; }));
        assert (changed ([] (auto& e) { e.host.prepare = 4; }) && changed ([] (auto& e) { e.host.clockEpoch = 5; }));
        assert (changed ([] (auto& e) { e.host.frames = 128; }));
        was.route = next.route = 1;
        assert (! changed ([] (auto& e) { e.host.frames = 128; e.host.clockEpoch = 5; }));
        assert (changed ([] (auto& e) { e.host.frames = 128; e.route = 0; }) && changed ([] (auto& e) { e.host.prepare = 4; }));
        // The way out of POST is read after its name: not yet read is not a change, even with a new callback size.
        was.wired = 1;
        assert (! changed ([] (auto& e) { e.wired = 0; e.host.frames = 128; e.host.clockEpoch = 5; }));
        auto resized = next; resized.wired = 0; resized.host.frames = 128;
        assert (! onlyCallbackSizeChanged (was, resized)); // a registration still ends when the way out is gone
        was.wired = 0;
        // A name in use is taken from the registration, never across the two roles or from an empty one.
        EndpointIdentity here {}; here.post = was.post; here.route = 0; here.host.prepare = was.host.prepare;
        EndpointIdentity named = was; std::strcpy (named.project, "song"); std::strcpy (named.instance, "me");
        assert (takeName (named, here) && ! std::strcmp (here.project, "song") && ! std::strcmp (here.instance, "me") && here.route == 0);
        here.host.prepare = was.host.prepare + 1; assert (! takeName (named, here));
        here.host.prepare = was.host.prepare; here.post = ! was.post; assert (! takeName (named, here));
        assert (! takeName (EndpointIdentity {}, here));
        // The first blocks after a gap or in a new size: the same stop, only not steady yet.
        auto first = was.host;
        first.frames = 128; first.clockEpoch = 9; first.buffer = 0; first.deviceIdentity = 0;
        assert (sameUntilSteady (was, first));
        was.route = 2; assert (! sameUntilSteady (was, first)); was.route = 1;
        first.prepare = 4; assert (! sameUntilSteady (was, first));
    }
    Doubt doubt;
    assert (doubt.asks (441, 480, 12) && doubt.delivered == 480 && doubt.frames == 441);
    assert (! doubt.asks (441, 480, 12) && doubt.delivered == 0);
    assert (doubt.asks (441, 480, 12)); // an answered question is not remembered
    assert (doubt.asks (256, 512, 12) && doubt.asks (441, 480, 12) && doubt.asks (441, 480, 13));
    Doubt quiet;
    assert (! quiet.asks (480, 480, 12) && ! quiet.asks (1024, 512, 12) && ! quiet.asks (512, 0, 12));
    assert (quiet.asks (512, 480, 12));
    // 528 arriving: 528 is taken as it is, 512 is asked about once.
    Doubt odd;
    assert (! odd.asks (528, 528, 12) && odd.asks (512, 528, 12) && ! odd.asks (512, 528, 12));
    // Recorded hosts that deliver one larger size while stopped: a choice that divides it is
    // taken at the first press, and what the book then holds is what a second press gave.
    assert (deliversLarger (3, "ProTools", true, 1024) && deliversLarger (2, "Studio Pro", false, 2048));
    assert (! deliversLarger (3, "ProTools", true, 512) && ! deliversLarger (3, "ProTools", true, 2048));
    assert (! deliversLarger (2, "Studio Pro", true, 2048) && ! deliversLarger (2, "Studio Pro", false, 1024));
    assert (! deliversLarger (2, "Cubase16", true, 1024) && ! deliversLarger (2, "Live", false, 1024));
    assert (! deliversLarger (3, "Pro Tools", false, 1024) && ! deliversLarger (2, "Studio One", false, 2048));
    Doubt first;
    assert (! first.asks (256, 1024, 12, true) && first.delivered == 0);
    assert (! first.asks (32, 1024, 12, true) && ! first.asks (512, 1024, 12, true));
    assert (first.asks (441, 1024, 12, true) && ! first.asks (441, 1024, 12, true)); // not a divisor
    assert (first.asks (384, 1024, 12, true) && first.asks (1056, 1024, 12, true));
    assert (first.asks (256, 1024, 12, false) && ! first.asks (256, 1024, 12, false)); // other hosts: as before
    {
        auto r = offered (HostEvidence {}).request;
        std::strcpy (r.executable, "ProTools");
        r.prepare = 12; r.rate = 48000; r.wrapper = 3; r.now = 1000;
        const auto press = [&] (Book& book, Doubt& question, bool larger) {
            if (question.asks (256, 1024, r.prepare, larger)) return false;
            r.frames = 256;
            return book.confirm (r);
        };
        Book once, twice;
        Doubt quietly, asking;
        assert (press (once, quietly, true));
        assert (! press (twice, asking, false) && press (twice, asking, false));
        Word a = 0, b = 0;
        assert (once.peek (a) == 256 && twice.peek (b) == 256 && a == b && a != 0);
    }
    // The arriving size changed after the menu opened: the asked value stays offered.
    auto kept = arriving (480);
    offer (kept, 528);
    assert (accepts (kept, 528) && accepts (kept, 960) && ! accepts (kept, 1056));
    constexpr Word ms = 1000000;
    PassiveObservation passive;
    Word tick = 1000 * ms;
    std::int64_t render = 0;
    const auto run = [&] (int blocks, Word prepare = 12) {
        for (int i = 0; i < blocks; ++i) { passive.observeNativeBlock (stopped (tick, render, prepare)); tick += 10 * ms; render += 480; }
    };
    run (20);
    HostEvidence seen {};
    assert (passive.read (seen, tick - 5 * ms));
    const auto offer = offered (seen);
    run (20);
    assert (chosen (passive, offer, tick - 5 * ms));
    // One dropped block restarts the stopped clock while the menu is open.
    tick += 150 * ms; render += 480 * 15;
    run (20);
    HostEvidence later {};
    assert (passive.read (later, tick - 5 * ms) && later.clockEpoch != offer.clockEpoch);
    assert (chosen (passive, offer, tick - 5 * ms));
    // The choice may also land between two blocks of a busy host.
    assert (chosen (passive, offer, tick + 400 * ms));
    // A new preparation is another device buffer, even at the same rate.
    run (20, 13);
    assert (! chosen (passive, offer, tick - 5 * ms));

    const auto& l = offer.request;
    assert (stillOffered (offer, l.prepare, l.rate, l.wrapper));
    assert (! stillOffered (offer, l.prepare + 1, l.rate, l.wrapper) && ! stillOffered (offer, 0, l.rate, l.wrapper));
    assert (! stillOffered (offer, l.prepare, 44100, l.wrapper) && ! stillOffered (offer, l.prepare, l.rate, 3));
    auto b = offer; b.request.post = 0; assert (! stillOffered (b, l.prepare, l.rate, l.wrapper));
    b = offer; b.clockEpoch = 0; assert (! stillOffered (b, l.prepare, l.rate, l.wrapper));
    b = offer; b.request.pid = 0; assert (! stillOffered (b, l.prepare, l.rate, l.wrapper));
    b = offer; b.request.instance[0] = '\0'; assert (! stillOffered (b, l.prepare, l.rate, l.wrapper));
    assert (! stillOffered (OfferScope {}, 0, 0, 0));
    std::puts ("confirmed buffer offer: clock restart, late block, new preparation ok");
}
