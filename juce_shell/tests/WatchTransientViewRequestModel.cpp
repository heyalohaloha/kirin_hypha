// Synthetic contract test using the editor's shared view-only policy. No JUCE, real FFI, files,
// device, plugin, XML writer, host notifier, or production reverse command is invoked.
#include "../src/HyphaWatchTransientView.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string_view>

namespace watch_transient_fixture
{
using hypha::watch::ViewCodes;
using u64 = std::uint64_t;
using Byte = std::uint8_t;
using Code = hypha::watch::RequestAck;
enum class Cause { host, user, restore }; // Only the mock applied transaction carries request:<id>.
constexpr ViewCodes level { 1, 1, 1, 0 }, vu { 1, 2, 1, 0 }, history { 2, 3, 1, 2 },
                    spectrum { 3, 8, 1, 0 }, space { 4, 9, 1, 0 }, reference { 5, 10, 1, 0 };

struct Request { u64 ticket; Byte domain, page, target, range; Byte reserved[4]; };
static_assert (sizeof (Request) == 16 && offsetof (Request, domain) == 8);

struct Key { u64 id, generation; }; // generation is bound in the mock; it is not an added FFI argument.
bool sameKey (Key a, Key b) { return a.id == b.id && a.generation == b.generation; }
struct Publication { ViewCodes view; Cause cause; u64 request; };
struct Pending { Request request; Key owner; ViewCodes exactView; };

struct Transport
{
    bool connected = true, optIn = false;
    std::array<std::optional<Key>, 2> visibleWindows {};
    std::optional<Pending> awaiting, taken;
    std::optional<Code> reply;
    Publication published { level, Cause::host, 0 };
    unsigned changes = 0;

    std::optional<Key> visibleKey (u64 id) const
    {
        for (const auto& key : visibleWindows)
            if (key && key->id == id) return key;
        return {};
    }
    Byte take (u64 window, Request* out)
    {
        const auto live = visibleKey (window);
        if (!connected || !optIn || !live || !out || !awaiting || !sameKey (awaiting->owner, *live))
            return 0;
        taken = awaiting; awaiting.reset(); *out = taken->request; return 1;
    }
    bool current (u64 window, u64 ticket) const
    {
        const auto live = visibleKey (window);
        return connected && optIn && taken && live && sameKey (taken->owner, *live) && taken->request.ticket == ticket;
    }
    void ack (u64 live, u64 ticket, Code code)
    {
        if (!current (live, ticket)) return;
        reply = code; taken.reset(); // Same-view success does not update the view, cause, or sequence.
    }
    bool applied (u64 live, u64 ticket, u64 opened, u64, ViewCodes readBack)
    {
        if (!current (live, ticket) || opened == 0 || taken->exactView != readBack)
            return false;
        // One exact request, target ownership, checked view, cause, and ACK or no mutation.
        published = { readBack, Cause::host, ticket }; ++changes;
        reply = Code::applied; taken.reset(); return true;
    }
    void local (ViewCodes visible, Cause cause)
    { published = { visible, cause, 0 }; ++changes; }
};

// Test-only stub names in the fixture namespace; these export no C ABI and perform no I/O.
inline Byte kirin_hypha_watch_take_request (Transport& fake, u64 live, Request* out)
{ return fake.take (live, out); }
inline void kirin_hypha_watch_ack_request (Transport& fake, u64 live, u64 ticket, Code code)
{ fake.ack (live, ticket, code); }
inline bool kirin_hypha_watch_applied_request (Transport& fake, u64 live, u64 ticket,
    u64 opened, u64 touched, Byte domain, Byte page, Byte target, Byte range)
{ return fake.applied (live, ticket, opened, touched, { domain, page, target, range }); }

struct Protection
{
    bool keep = false, listen = false, blind = false, offline = false, restoring = false;
    std::optional<u64> lastLocal;
};
std::optional<Code> refusal (const Protection& p, u64 now, bool visible)
{
    const bool local = p.lastLocal && (now < *p.lastLocal || now - *p.lastLocal < 1000);
    return hypha::watch::refuseViewRequest ({ p.keep, p.listen, p.blind, p.offline, p.restoring, local, visible });
}

struct NonViewEvidence
{
    // Opaque fixtures, not generated/saved by this helper. A real acceptance harness must
    // substitute exact bytes from existing state/prefs readers and listener/audio captures.
    std::array<Byte, 8> xml { '<', 'X', 'M', 'L', '/', '>', 0, 255 };
    std::array<Byte, 6> preference { '{', '}', 0, 1, 2, 3 };
    std::array<std::uint32_t, 4> audioBits { 0x80000000u, 0, 0x3f800000u, 0x7fc00000u };
    u64 notifyHost = 41, pair = 7, keep = 11, record = 15;
    bool operator== (const NonViewEvidence& q) const
    { return xml == q.xml && preference == q.preference && audioBits == q.audioBits
        && notifyHost == q.notifyHost && pair == q.pair && keep == q.keep && record == q.record; }
};

struct Editor
{
    std::string_view name = "Same synthetic name";
    Key key {};
    u64 opened = 200, touched = 201;
    bool visible = true;
    Protection guard;
    NonViewEvidence bytes {};
    ViewCodes preferred = level;
    ViewCodes presented = level; // Own test stand-in for *actual* publishWatchWindow projection.
    std::optional<ViewCodes> transient;
    unsigned renders = 0;
    u64 presentationOwner = 0;

    void renderOnly (ViewCodes view)
    { presented = view; ++renders; ++presentationOwner; }
    ViewCodes readRendered() const { return presented; }

    void clear (Transport& t, Cause cause)
    {
        if (!transient) return;
        transient.reset();
        if (visible && readRendered() != preferred)
        { renderOnly (preferred); t.local (readRendered(), cause); }
    }

    void localSelect (Transport& t, ViewCodes next, u64 now)
    {
        guard.lastLocal = now; transient.reset();
        preferred = next; renderOnly (next); t.local (readRendered(), Cause::user);
    }

    // Recheck life and protection both before display work and before committing ACK. The
    // afterRender seam lets the model inject stale/readback/connection cases *at that boundary*.
    template<class AfterRender> void tick (Transport& t, u64 now, AfterRender afterRender)
    {
        if (!t.connected || !t.optIn || !visible || guard.keep || guard.listen || guard.blind
            || guard.restoring || guard.offline)
            clear (t, Cause::restore);
        if (!visible) return;
        Request request {};
        const auto who = key;
        if (!kirin_hypha_watch_take_request (t, who.id, &request)) return;
        const auto deny = [&](Code why) { kirin_hypha_watch_ack_request (t, who.id, request.ticket, why); };
        if (const auto why = refusal (guard, now, visible)) { deny (*why); return; }
        if (request.ticket == 0 || request.reserved[0] || request.reserved[1] || request.reserved[2] || request.reserved[3])
        { deny (Code::invalid); return; }

        const auto prior = readRendered();
        const auto exact = hypha::watch::resolveTransientView (prior, { request.domain, request.page, request.target, request.range });
        if (!exact) { deny (Code::unsupported); return; }
        const auto desired = *exact;
        if (prior == desired) { deny (Code::applied); return; }
        const auto beforeEvidence = bytes; // Test harness observer only; not a proposed runtime read.
        renderOnly (desired);
        const auto ourPresentation = presentationOwner;
        afterRender (*this, t);

        if (!sameKey (key, who)) return; // Never restore or publish into a replaced window.
        const auto rollbackOurPresentation = [&] {
            if (visible && presentationOwner == ourPresentation) renderOnly (prior);
        };
        const auto after = readRendered();
        if (const auto why = refusal (guard, now, visible))
        {
            if (*why == Code::closed) transient.reset();
            else if (presentationOwner == ourPresentation && *why != Code::user && transient)
                clear (t, Cause::restore);
            else rollbackOurPresentation();
            deny (*why); return;
        }
        if (presentationOwner != ourPresentation
            || !hypha::watch::sameRenderedView (desired, [&] { return after; }) || !(bytes == beforeEvidence))
        {
            rollbackOurPresentation(); deny (Code::unsupported); return;
        }
        if (!kirin_hypha_watch_applied_request (t, who.id, request.ticket, opened, touched,
                after[0], after[1], after[2], after[3]))
        { rollbackOurPresentation(); return; }
        transient = after;
    }
};
void stage (Transport& t, Key owner, u64 ticket, ViewCodes view)
{
    t.reply.reset();
    t.awaiting = Pending { { ticket, view[0], view[1], view[2], view[3], {} }, owner, view };
}

template<class Check> void verifyCurrentAckRetry (Check check)
{
    using namespace hypha::watch;
    const CurrentViewAck original { 11, 3, 0, 5, 7, level };
    CurrentViewAckRetry pending;
    unsigned confirmations = 0;
    const auto tick = [&] (const CurrentViewAck& now, bool allowed, bool live, RequestGuards guard)
    {
        if (const auto saved = pending.consume(); saved && saved->stillCurrent (now)
            && allowed && live && ! refuseViewRequest (guard))
            ++confirmations;
    };
    for (const auto terminal : { CurrentAck::confirmed, CurrentAck::terminal })
    {
        pending.remember (original, terminal);
        tick (original, true, true, {});
    }
    check (confirmations == 0, "already-confirmed and terminal replies never schedule a retry");
    pending.remember (original, CurrentAck::contended);
    tick (original, true, true, {});
    tick (original, true, true, {});
    check (confirmations == 1, "one pre-confirm contention preserves only one retry");
    for (int changed = 0; changed < 5; ++changed)
    {
        auto now = original;
        if (changed == 0) ++now.window;
        if (changed == 1) ++now.authority;
        if (changed == 2) ++now.engine;
        if (changed == 3) ++now.local;
        if (changed == 4) now.view = history;
        pending.remember (original, CurrentAck::contended);
        tick (now, true, true, {});
    }
    pending.remember (original, CurrentAck::contended);
    tick (original, false, true, {});
    pending.remember (original, CurrentAck::contended);
    tick (original, true, false, {});
    RequestGuards recordingOrKeep;
    recordingOrKeep.keep = true;
    pending.remember (original, CurrentAck::contended);
    tick (original, true, true, recordingOrKeep);
    tick (original, true, true, {});
    check (confirmations == 1, "changed lifetime, missing consent, expiry and Record/Keep do not retry");
}

int run()
{
    Editor first, second;
    first.key = { 1, 10 }; second.key = { 2, 20 }; // Same name and opening time aren't authority.
    Transport t;
    t.visibleWindows = { first.key, second.key };
    const auto noChange = [](Editor&, Transport&) {};
    const auto original = first.bytes;
    unsigned failed = 0;
    const auto check = [&](bool pass, const char* issue)
    { if (!pass) { ++failed; std::cerr << "Watch transient view: " << issue << '\n'; } };
    verifyCurrentAckRetry (check);
    stage (t, first.key, 1, history); first.tick (t, 5000, noChange);
    check (!t.reply && first.renders == 0, "opt out doesn't take or display");
    t.optIn = true;
    second.tick (t, 5000, noChange);
    check (!t.reply && second.renders == 0, "same title / time doesn't target second window");
    first.tick (t, 5000, noChange);
    check (t.reply == Code::applied && t.published.request == 1 && t.published.view == history
        && first.readRendered() == history && first.transient == history && second.readRendered() == level,
        "applied discloses readback and ACK for same window, once");
    const auto previousCount = t.changes;
    stage (t, first.key, 2, history); first.tick (t, 6000, noChange);
    check (t.reply == Code::applied && t.changes == previousCount && t.published.request == 1
        && first.renders == 1, "same page returns success without relabeling cause or updating sequence");
    t.connected = false; first.tick (t, 6000, noChange);
    check (t.published.cause == Cause::restore && t.published.request == 0 && t.published.view == level
        && !first.transient && first.readRendered() == level, "disconnect restores local preferred page, not request");
    t.connected = true;

    // Explicit no-render checks of guard priorities, including same-tick all busy.
    const std::array<Protection, 6> guards {{
        { true, true, true, true, true, 4999 }, { false, true, true, true, true, 4999 },
        { false, false, true, true, true, 4999 }, { false, false, false, true, true, 4999 },
        { false, false, false, false, true, 4999 }, { false, false, false, false, false, 4999 }
    }};
    const std::array<Code, 6> reasons { Code::keep, Code::listen, Code::blind, Code::offline, Code::restore, Code::user };
    const auto beforeGuards = first.renders;
    for (std::size_t i = 0; i != guards.size(); ++i)
    {
        first.guard = guards[i]; stage (t, first.key, 10 + i, history); first.tick (t, 5000, noChange);
        check (t.reply == reasons[i] && first.renders == beforeGuards, "preflight refusal order without render");
    }
    first.guard = {};
    first.visible = false; t.visibleWindows[0].reset();
    stage (t, first.key, 20, history); first.tick (t, 5000, noChange);
    check (!t.reply && first.renders == beforeGuards, "hidden window does not take a request");
    first.visible = true; t.visibleWindows[0] = first.key;
    for (const auto page : { reference, space, spectrum, vu })
    {
        stage (t, first.key, 30, page); first.tick (t, 5000, noChange);
        check (t.reply == Code::unsupported && first.renders == beforeGuards, "unsupported or unproven page never rendered");
    }

    stage (t, first.key, 40, history);
    first.tick (t, 5000, [](Editor& e, Transport&) { e.presented = vu; });
    check (t.reply == Code::unsupported && first.readRendered() == level && t.published.request == 0,
        "requested tuple doesn't replace the real mismatched view in ACK; restore prior view");
    stage (t, first.key, 41, history);
    first.tick (t, 5000, [](Editor& e, Transport& pipe) {
        ++e.key.generation;
        pipe.visibleWindows[0] = e.key;
        e.renderOnly (level);
    });
    check (!t.reply && t.published.request == 0 && first.readRendered() == level,
        "window generation changed between render and applied: no ACK or request cause");
    stage (t, first.key, 42, history);
    first.tick (t, 5000, [](Editor&, Transport& pipe) { pipe.connected = false; });
    check (!t.reply && t.published.request == 0 && first.readRendered() == level, "disconnect at readback rolls back");
    t.connected = true;

    stage (t, first.key, 43, history);
    first.tick (t, 5000, [](Editor& e, Transport& pipe) { e.localSelect (pipe, vu, 5000); });
    check (t.reply == Code::user && t.published.cause == Cause::user && t.published.request == 0
        && first.readRendered() == vu, "on a local override, rollback must not overwrite the newer user's choice");
    first.localSelect (t, level, 6000);
    stage (t, first.key, 44, history);
    first.tick (t, 7001, [](Editor& e, Transport&) { e.bytes.preference[1] ^= 1; });
    check (t.reply == Code::unsupported && first.readRendered() == level && t.published.request == 0,
        "mock catches changed preference bytes even with the right rendered page");
    first.bytes = original; // Reset the synthetic observation only.

    // 100 distinct synthetic requests interleave actual presented-view proofs with same-view ACKs.
    for (u64 i = 0; i != 100; ++i)
    {
        const auto view = i % 4 < 2 ? level : history;
        stage (t, first.key, 100 + i, view); first.tick (t, 8000 + i, noChange);
        check (t.reply == Code::applied && first.readRendered() == view && first.bytes == original
            && second.bytes == original && second.readRendered() == level,
            "each request leaves opaque XML/pref bytes, audio bits, host notifications and pair/record facts intact");
    }
    first.guard.blind = true; first.tick (t, 9000, noChange);
    check (!first.transient && first.readRendered() == level && t.published.request == 0
        && t.published.cause == Cause::restore && first.bytes == original, "BLIND entry retires transient without changing owner facts");
    first.guard = {};
    stage (t, first.key, 210, history); first.tick (t, 9100, noChange);
    first.guard.restoring = true; first.tick (t, 9101, noChange);
    check (!first.transient && first.readRendered() == level && t.published.cause == Cause::restore,
        "state restore retires overlay even when existing preferred coordinates did not change");
    first.guard = {};
    stage (t, first.key, 211, history); first.tick (t, 9200, noChange);
    first.visible = false; t.visibleWindows[0].reset(); first.tick (t, 9201, noChange);
    check (!first.transient && t.published.request == 211, "closing retires local overlay; no extra request or sync to a hidden editor");
    return failed == 0 ? 0 : 1;
}
}

int main() { return watch_transient_fixture::run(); }
