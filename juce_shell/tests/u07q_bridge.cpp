// Exercise the qualification-only native adapter contract in this bridge test.
#ifndef KIRIN_HYPHA_U07Q
 #define KIRIN_HYPHA_U07Q 1
#endif
#include "u07q/Authority.h"
#include <cstring>
#include <iostream>

static bool recoveredOutput (unsigned why, bool changedPair, bool reprepare = false,
                             bool delayPreReceipt = false)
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
        if (! delayPreReceipt || ! wrote)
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
    if (! sawClear || ! wrote || api.trial_start (owner, 2, 1500)) return false;
    if (delayPreReceipt == (interruptedPreStopAck (owner) != 0)) return false;
    run->relative.ticket = run->binding.run;
    run->relative.qualified.store (true);
    run->capture.store (true);
    const Format format {9, 48000, 256, 2, 1, 32};
    const Format actual {reprepare ? 15u : 9u, 48000, 256, 2, 1, 32};
    Previous previous;
    previous.expected = post;
    run->callbackFailed (why, facts.callback_ns, why == 8 ? tapB : pre, format, 1,
                         why == 8 ? FailureKind::order : FailureKind::host, &previous);
    if (! run->needsInterruptedTail()) return false;
    run->interruptedTail.preStopped.store (interruptedPreStopAck (owner) != 0);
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
            run->interruptedTail.observe (side, clock, actual, clock.callbackNanos, quiet);
            if (side != post) continue;
            facts.callback_ns = clock.callbackNanos;
            facts.exact_pair = exactPair ? 3 : 99;
            signal_measure::NativeRenderAuthority::Facts fresh {};
            const bool stamp = authority.observe (true, clock, fresh);
            if (stamp && fresh.releasePrepareEpoch != format.epoch) return std::uint8_t {255};
            facts.prepare_epoch = stamp ? fresh.releasePrepareEpoch : actual.epoch;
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
    if (delayPreReceipt)
    {
        // Time passing, the renderer going away and POST silence still
        // cannot manufacture PRE's native stop receipt.
        for (unsigned i = 0; i < 101; ++i)
            if (cycle (true, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE) return false;
        if (run->interruptedTail.request (facts.callback_ns) || api.trial_release_tail (owner)) return false;
        api.pre_rt_invalidate (prePort); // original PRE callback, not a new owner
        api.trial_service (owner);
        if (! interruptedPreStopAck (owner)) return false;
        run->interruptedTail.preStopped.store (true);
    }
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
    if (! run->interruptedTail.request (facts.callback_ns) || ! api.trial_release_tail (owner)
        || cycle (true, true) != KIRIN_SIGNAL_RT_TAIL_ACTIVE
        || cycle (true, true) != KIRIN_SIGNAL_RT_PASSIVE
        || ! authority.permitsQualificationPass (facts.callback_ns) || ! api.trial_reclaimed (owner))
        return false;
    // Ordinary nonzero input is unchanged after the proven release. This
    // is a provider-level continuation, not a DAW playback observation.
    pcm.fill (.001f);
    const auto ordinary = pcm;
    return api.post_rt_block (postPort, &facts, ordinary.data(), pcm.data(), nullptr) == KIRIN_SIGNAL_RT_PASSIVE
        && pcm == ordinary;
}

// Through the actual U07Q provider, with independent synthetic A, B and M.
// M's deliberately altered level below isn't a compressor emulation.
static bool toneCrossing (bool hostZero, float scaleM, bool legacy = false, bool bLeak = false)
{
    using namespace hypha;
    using namespace hypha::u07q;
    const std::string row = R"({"os_build":"macOS 22C1","architecture":"x86_64","executable":"REAPER",
        "host_version":"7 / build 9","wrapper":2,"rate_hz":48000,"frames":512,
        "buffer_frames":512,"precision":32,"channels":2})";
    const auto json = R"({"project":"project","pre_id":"first","post_id":"second","tone":true,"peak_dbfs":-20,"clock_source":4,"pin":)"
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
    facts.exact_pair = 3; facts.frames = facts.buffer_frames = 512; facts.rate_hz = 48000;
    facts.wrapper = 2; facts.precision = 32; facts.channels = 2;
    facts.transport = facts.recording = facts.offline = facts.bypassed = 1;
    facts.peak_valid = facts.position_valid = 1;
    facts.render_source = KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
    constexpr std::int64_t overlap = 227840;
    constexpr unsigned crossing = 512 + 4096 + 24;
    facts.render_position = overlap - 101 * 512;
    facts.callback_ns = 1;
    std::vector<float> a, b;
    const float* m = nullptr;
    std::size_t count = 0;
    std::int64_t origin = 0;
    unsigned afterCapture = 0;
    for (unsigned i = 0; i < 800; ++i)
    {
        float left[512] {}, right[512] {}, postInput[1024] {};
        std::uint32_t written = 0;
        facts.prepare_epoch = 8;
        facts.callback_ns += 10666666;
        facts.render_position += 512;
        api.pre_rt_block (prePort, &facts, left, right, &written);
        if (i == 100 && ! api.trial_start (owner, 1, 1500)) return false;
        if (i == 109)
        {
            if (facts.render_position != overlap + 4608 || written != 512
                || ! (left[24] > 0.f && left[24] < 1.e-17f && right[24] == left[24])
                || ! (left[23] > 1.e-7f && left[25] < -1.e-7f)) return false;
            std::uint32_t bits {};
            std::memcpy (&bits, &left[24], sizeof bits);
            std::cout << "Sine index 24, PRE table 4120, overlap 4632: " << left[24]
                      << " bits " << std::hex << bits << std::dec << '\n';
            if (hostZero) { left[24] = 0.f; right[24] = -0.f; }
        }
        for (int frame = 0; frame < 512; ++frame)
        {
            if (i >= 100) { a.push_back (left[frame]); a.push_back (right[frame]); }
            postInput[frame * 2] = left[frame] * scaleM;
            postInput[frame * 2 + 1] = right[frame] * scaleM;
        }
        facts.prepare_epoch = 9;
        ++facts.callback_ns;
        const auto status = api.post_rt_block (postPort, &facts, postInput, left, right);
        if (status & KIRIN_SIGNAL_RT_CAPTURED) facts.capture_offset += 512;
        if (i >= 100)
            for (int frame = 0; frame < 512; ++frame)
            { b.push_back (left[frame]); b.push_back (right[frame]); }
        api.trial_service (owner);
        const auto polled = api.poll (session.get(), &m, &count, &origin);
        if (! polled) return false;
        if (polled == 2 && ++afterCapture == 3 && ! api.trial_release_tail (owner)) return false;
        if (api.trial_reclaimed (owner)) break;
    }
    if (! api.trial_reclaimed (owner) || ! m || origin != overlap || count <= 2 * crossing
        || count > a.size() || (hostZero && (a[2 * crossing] != 0 || a[2 * crossing + 1] != 0))) return false;
    for (std::size_t i = 0; i < count; ++i)
        if (m[i] != a[i] * scaleM) return false;
    if (scaleM != 1.f && m[2 * (crossing - 1)] == a[2 * (crossing - 1)]) return false;
    if (bLeak) b[1] = 1e-7f; // a real B rejection, before the A tone
    TinyTapAudit info;
    auto& audit = info.taps;
    const auto end = origin + static_cast<std::int64_t> (a.size() / 2);
    const auto verdict = legacy
        ? concludeWithAudit (session.get(), owner, a.data(), b.data(), a.size(), origin, end, &audit)
        : concludeWithTinyAudit (session.get(), owner, a.data(), b.data(), a.size(), origin, end, &info);
    std::cout << "hostZero=" << hostZero << " legacy=" << legacy << " B leak=" << bLeak
              << " M scale=" << scaleM << " verdict=" << +verdict << " A/B state=" << audit.state
              << ", frame=" << audit.frame << ", channel=" << audit.channel
              << ", zeroSignChanges=" << audit.zeroSignChanges << ", tinyFlushCount=" << info.tinyFlushCount
              << ", first=" << info.tinyFlushFirstFrame << '/' << info.tinyFlushFirstChannel << '\n';
    if (audit.zeroSignChanges != 0) return false;
    if (hostZero && ! legacy)
    {
        if (info.tinyFlushCount != 2 || info.tinyFlushFirstFrame != crossing || info.tinyFlushFirstChannel != 0)
            return false;
    }
    else if (info.tinyFlushCount || info.tinyFlushFirstFrame || info.tinyFlushFirstChannel) return false;
    if (bLeak) return verdict == 0 && audit.state == 2 && audit.frame == 0 && audit.channel == 1;
    if (legacy && hostZero)
        return verdict == 0 && audit.state == 3 && audit.frame == crossing && audit.channel == 0;
    if (scaleM >= 10.f) return verdict == 0 && audit.state == 4; // A matches but M still rejects excessive gain
    return verdict == 1 && audit.state == 4;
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
    TinyTapAudit tiny {{4, 9, 1, 2}, 31, 30, 1};
    if (concludeWithTinyAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, &tiny) != 0
        || tiny.taps.state || tiny.taps.frame || tiny.taps.channel || tiny.taps.zeroSignChanges
        || tiny.tinyFlushCount || tiny.tinyFlushFirstFrame || tiny.tinyFlushFirstChannel) return 11;
    tiny.tinyFlushCount = 7;
    if (concludeWithAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, &tiny.taps) != 0
        || tiny.tinyFlushCount != 7) return 12; // an old audit must not overwrite a following word
    if (concludeWithTinyAudit (session.get(), owner, nullptr, nullptr, 0, 0, 0, nullptr) != 0) return 13;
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
    if (! recoveredOutput (1, true)) return 41; // A7: generic first reason cannot unstick pair loss
    if (! recoveredOutput (1, false, true, true)) return 44; // A3: render lifecycle + late original PRE
    if (! recoveredOutput (14, false, true, true)) return 45; // A4: transport + late original PRE
    if (! recoveredOutput (1, false, true)) return 46; // A6: old owner, restored shape, new epoch
    if (! toneCrossing (false, 1.f) || ! toneCrossing (false, .5f) || ! toneCrossing (true, 1.f)) return 42;
    if (! toneCrossing (true, .5f) || ! toneCrossing (true, 1.f, true)
        || ! toneCrossing (true, 1.f, false, true) || ! toneCrossing (true, 32.f)) return 43;
    return 0;
}
