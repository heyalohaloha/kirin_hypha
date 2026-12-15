#include "u07q/Authority.h"

static bool recoveredOutput (unsigned why, bool changedPair)
{
    using namespace hypha;
    using namespace hypha::u07q;
    const std::string row = R"({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":256,
        "buffer_frames":256,"precision":32,"channels":1})";
    const auto json = R"({"project":"project","pre_id":"first","post_id":"second","tone":false,"peak_dbfs":-20,"clock_source":4,"pin":)"
        + row + R"(,"pre":)" + row + R"(,"post":)" + row + "}";
    std::unique_ptr<Session, decltype (api.destroy)> session (
        api.create (reinterpret_cast<const std::uint8_t*> (json.data()), json.size(), 1, 1, 3, 8, 9),
        api.destroy);
    if (! session) return false;
    const auto run = makeRun (session.get(), {1, 1, 3, 4, 1, 1}, 1);
    if (! run) return false;
    auto* owner = run->owner.get();
    auto* prePort = api.trial_pre (owner);
    auto* postPort = api.trial_post (owner);
    KirinSignalRtFacts facts {};
    facts.route_plan = facts.route_prepare_epoch = facts.clock_id = facts.clock_epoch = 1;
    facts.exact_pair = 3; facts.frames = facts.buffer_frames = 256; facts.rate_hz = 48000;
    facts.wrapper = 2; facts.precision = 32; facts.channels = 1;
    facts.transport = facts.recording = facts.offline = facts.bypassed = 1;
    facts.peak_valid = facts.position_valid = 1;
    facts.render_source = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
    facts.callback_ns = 1000000000;
    std::array<float, 256> pcm {};
    bool sawClear = false, wrote = false;
    for (unsigned i = 0; i < 106; ++i)
    {
        facts.prepare_epoch = 8;
        facts.callback_ns += 5333333;
        facts.render_position += 256;
        if (i == 100 && ! api.trial_start (owner, 1, 1500)) return false;
        std::uint32_t frames = 0;
        api.pre_rt_block (prePort, &facts, pcm.data(), nullptr, &frames);
        if (frames)
        {
            wrote = true;
            api.trial_stop (owner);
        }
        facts.prepare_epoch = 9;
        ++facts.callback_ns;
        const auto original = pcm;
        const auto verdict = api.post_rt_block (postPort, &facts, original.data(), pcm.data(), nullptr);
        if (verdict & KIRIN_SIGNAL_RT_CAPTURED) facts.capture_offset += 256;
        sawClear |= (verdict & KIRIN_SIGNAL_RT_CONFIRMED_CLEAR) != 0;
        api.trial_service (owner);
    }
    if (! sawClear || ! wrote || ! interruptedPreStopAck (owner) || api.trial_start (owner, 2, 1500)) return false;
    run->relative.ticket = run->binding.run;
    run->relative.qualified.store (true);
    const Format format {9, 48000, 256, 2, 1, 32};
    Previous previous;
    previous.expected = post;
    run->callbackFailed (why, facts.callback_ns, why == 8 ? tapB : pre, format, 1,
                         why == 8 ? FailureKind::order : FailureKind::host, &previous);
    if (run->needsInterruptedTail() != (why != 1)) return false;
    run->interruptedTail.preStopped.store (true);
    if (changedPair) run->abort (3);
    std::atomic<bool> recording { false }, reported { true };
    Authority authority (true, 1, 1, format, run, recording, reported);
    HostProcessClock clock {};
    clock.hasPosition = true;
    clock.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
    clock.positionSamples = 32768; // actual *new* fixed position in this mock
    auto baseTime = facts.callback_ns + 1000000000;
    const auto cycle = [&] (bool quiet, bool exactPair) {
        std::uint8_t verdict = 255;
        for (auto side : { pre, tapA, post, tapB })
        {
            clock.callbackNanos = baseTime + 500 * side;
            // Our side enum is not callback order.
            if (side == tapA) clock.callbackNanos = baseTime + 500;
            if (side == post) clock.callbackNanos = baseTime + 1000;
            run->interruptedTail.observe (side, clock, format, clock.callbackNanos, quiet);
            if (side != post) continue;
            facts.callback_ns = clock.callbackNanos;
            facts.exact_pair = exactPair ? 3 : 99;
            signal_measure::NativeRenderAuthority::Facts fresh {};
            const bool stamp = authority.observe (true, clock, fresh);
            facts.render_source = stamp ? fresh.source : 0;
            facts.render_position = stamp ? fresh.position : 0;
            pcm.fill (quiet ? 0.f : 1.0e-5f);
            const auto original = pcm;
            verdict = api.post_rt_block (postPort, &facts, original.data(), pcm.data(), nullptr);
            if (verdict & KIRIN_SIGNAL_RT_CAPTURED) return std::uint8_t {255};
            api.trial_service (owner);
        }
        baseTime += 5333334;
        return std::uint8_t (verdict & KIRIN_SIGNAL_RT_STATUS_MASK);
    };
    for (unsigned i = 0; i < 101; ++i)
        if (cycle (true, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE) return false;
    if (changedPair)
        return ! run->interruptedTail.ready (facts.callback_ns) && api.trial_release_tail (owner) != 0
            && cycle (true, false) == KIRIN_SIGNAL_RT_TAIL_ACTIVE
            && cycle (true, true) == KIRIN_SIGNAL_RT_TAIL_ACTIVE && ! api.trial_reclaimed (owner);
    if (! run->interruptedTail.ready (facts.callback_ns) || ! api.trial_release_tail (owner)
        || cycle (true, false) != KIRIN_SIGNAL_RT_TAIL_ACTIVE
        || cycle (true, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE || api.trial_reclaimed (owner)) return false;
    if (! api.trial_release_tail (owner) || cycle (false, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE
        || run->interruptedTail.ready (facts.callback_ns)) return false;
    for (unsigned i = 0; i < 101; ++i)
        if (cycle (true, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE) return false; // no replay of either failed press
    return run->interruptedTail.ready (facts.callback_ns) && api.trial_release_tail (owner)
        && cycle (true, true) == KIRIN_SIGNAL_RT_TAIL_ACTIVE
        && cycle (true, true) == KIRIN_SIGNAL_RT_PASSIVE && api.trial_reclaimed (owner);
}

// Exercise the actual DLL/dylib and Rust ABI without a host or an audio device.
int main()
{
    using namespace hypha::u07q;
    const std::string row = R"({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":256,
        "buffer_frames":256,"precision":32,"channels":1})";
    const auto json = R"({"project":"project","pre_id":"first","post_id":"second","tone":false,"peak_dbfs":-20,"pin":)"
        + row + R"(,"pre":)" + row + R"(,"post":)" + row + "}";
    auto session = std::unique_ptr<Session, decltype (api.destroy)> (
        api.create (reinterpret_cast<const std::uint8_t*> (json.data()), json.size(), 1, 2, 3, 8, 9),
        api.destroy);
    if (! session) return 1;
    const receipts::Binding binding { 1, 2, 3, 4, 1, 2 };
    auto run = makeRun (session.get(), binding, 1);
    if (! run || ! run->owner || ! run->exchange) return 2;
    if (makeRun (session.get(), binding, 1)) return 3;
    auto* owner = run->owner.get();
    if (! api.trial_pre (owner) || ! api.trial_post (owner)) return 4;
    if (api.trial_ready (owner) || api.trial_start (owner, 1, 1500)) return 5;
    // Invalid inputs must not retain evidence from another attempt.
    TapAudit audit { 4, 9, 1, 2 };
    if (concludeWithAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, &audit) != 0
        || audit.state || audit.frame || audit.channel || audit.zeroSignChanges) return 6;
    if (concludeWithAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, nullptr) != 0
        || api.conclude (session.get(), owner, nullptr, nullptr, 0, 0, 0) != 0) return 7;
    api.trial_stop (owner);
    // First writer wins, including the metadata. No sleep or simulated
    // callback identifiers. Join both writers before inspecting the record.
    for (int i = 0; i < 64; ++i)
    {
        Run race;
        std::thread callback ([&] {
            race.callbackFailed (8, 333, tapB, Format { 5, 48000, 512, 2, 2, 32 },
                                 2, FailureKind::format);
        });
        race.preparationChanged (pre, 7, 9, 111);
        callback.join();
        if (! race.failed.load() || ! race.failurePublished.load() || race.reason.load() != 8) return 8;
        const auto& why = race.firstFailure;
        if (race.interruptedAt.load() == 111)
        {
            if (why.kind != FailureKind::preparation || why.actual != pre
                || why.pinnedRevision != 7 || why.seenRevision != 9 || why.observed.epoch) return 9;
        }
        else if (race.interruptedAt.load() != 333 || why.kind != FailureKind::format
                 || why.actual != tapB || why.observed.epoch != 5 || why.pinnedRevision) return 10;
    }
    for (unsigned why : {8u, 11u, 12u, 14u})
        if (! recoveredOutput (why, false)) return 20 + static_cast<int> (why);
    if (! recoveredOutput (14, true)) return 40;
    if (! recoveredOutput (1, true)) return 41; // A7: generic revocation, not a resumable host interruption
    return 0;
}
