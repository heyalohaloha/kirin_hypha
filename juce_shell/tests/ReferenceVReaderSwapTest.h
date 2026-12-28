#pragma once
#include "ReferenceVersionSwitchTest.h"
#include "ReferenceBlindPressFixture.h"
#include "../src/HyphaReferenceComponent.h"
#include "../src/HyphaReferenceStatusModel.h"

#if JUCE_MAC
#include <poll.h>
#include <sys/event.h>
#include <cerrno>
#include <cstdio>
#include <condition_variable>
#include <mutex>
namespace hypha::reference_audition
{
struct VReaderSwapFixture
{
    using R = RuntimeV2Controller;
    using Clock = R::SwapClock;
    static juce::Thread& ordinaryWorker (R& r) noexcept { return r; }
    static void claim (R& r) { r.claimVReaderSwap (Clock::now()); r.admitVReaderSwap(); }
    static void claimUnpooled (R& r)
    {
        r.claimVReaderSwap (Clock::now());
        r.vSwap.value().worker.reset (new DevicePagePreparation);
        r.admitVReaderSwap();
    }
    static auto& ticket (R& r) { return r.vSwap; }
    static void prepare (R& r) { r.prepareVReaderSwap(); }
    static bool blindActive (R& r) { return r.blind.ongoing() && r.snapshot().blindPhase != ref::BlindPhase::invalidated; }
    static bool commit (R& r) { return r.commitVReaderSwap(); }
    static bool awaitCommit (R& r)
    {
        const auto end = Clock::now() + std::chrono::seconds (2);
        do { if (commit (r)) return true; std::this_thread::yield(); } while (Clock::now() < end);
        return false;
    }
    static auto retire (R& r, std::uint64_t id) { return r.retireVReaderSwap (id); }
    static bool expire (R& r, std::uint64_t id, Clock::time_point now) { return r.expireVReaderSwap (id, now); }
    static void poll (R& r) { r.serviceACapture (r.requestedConfiguration); }
    static void holdReader (R& r, juce::WaitableEvent& entered, juce::WaitableEvent& done)
    {
        const juce::ScopedLock lock (r.currentPages().readerLock);
        entered.signal(); done.wait (5000);
    }
    static bool restartPageRefill (R& r)
    {
        auto& bank = r.currentPages();
        return bank.isThreadRunning() || bank.startThread (juce::Thread::Priority::normal);
    }
    static AudioPages& spare (R& r) { return r.nextPages(); }
    static auto blindFacts (R& r) { return r.blind.snapshot(); }
    static auto blindSession (R& r) { return r.blind.activeSessionIdentity(); }
    static void setTrackingGain (R& r, float linear) { r.bLinearGain.store (linear, std::memory_order_release); }
    static bool reportSyntheticMediaAbsent (R& r)
    {
        if (!r.versionReattachIntent) return false;
        r.versionReattachIntent->intent.evidence = ref::ReferenceVersionReattachIntent::MediaEvidence::physicallyUnavailable;
        return true; // Only the OS mount observation is simulated, not audio or a new reader.
    }
    static bool ageReattachPastDeadline (R& r)
    {
        if (!r.versionReattachIntent) return false;
        r.versionReattachIntent->intent.expiry = ref::ReferenceVersionReattachIntent::Clock::now()
            - std::chrono::milliseconds (1);
        return true;
    }
    static bool ageBoundVersionPastDeadline (R& r)
    {
        if (!r.heldSelection.facts.reattachDeadline) return false;
        r.heldSelection.facts.reattachDeadline = ref::ReferenceVersionReattachIntent::Clock::now()
            - std::chrono::milliseconds (1);
        return true;
    }
    static std::optional<Clock::time_point> advanceBoundVersionClock (R& r, std::chrono::seconds elapsed)
    {
        auto& deadline = r.heldSelection.facts.reattachDeadline;
        if (deadline) *deadline -= elapsed; // Advance fixture elapsed time without sleeping.
        return deadline;
    }
    static std::optional<Clock::time_point> pendingExpiry (R& r)
    { return r.versionReattachIntent ? std::optional { r.versionReattachIntent->intent.expiry } : std::nullopt; }
    static void retryMediaPathNow (R& r) { r.sourceRetryAtMs = 0; r.sourceRetryFailure.clear(); }
    static bool blindWaiting (R& r) { return r.versionBlindWaiting.load (std::memory_order_acquire); }
    static auto heard (R& r) { return r.bAudibleConfirmations.load(); }
    static bool expireArmedFirstBlock (R& r)
    {
        if (!firstBlockArmed (r)) return false;
        r.firstReattachDeadlineNs.store (std::chrono::duration_cast<std::chrono::nanoseconds> (
            Clock::now().time_since_epoch()).count() - 1);
        return true;
    }
    static bool firstBlockArmed (R& r)
    { const auto token = r.firstReattachBlock.load(); return token != 0 && token != R::withdrawnFirstReattach; }
    static void waitForPrivateCopy (R& r)
    {
        if (r.reattachCopyCheck.valid()) r.reattachCopyCheck.wait_for (std::chrono::seconds (2));
    }
    static void setBeforeBankChange (void (*hook)()) { R::beforeVSwapBankChangeForTest.store (hook); }
    static auto serial (R& r) { return r.swapSerial; }
};
}

namespace v_direct_test
{
namespace ctl = hypha::tests::reference_control;
using Access = ref::VReaderSwapFixture;
using R = ref::RuntimeV2Controller;
namespace rev = ref::revision_detail;

struct Device
{
    explicit Device (const ref::RuntimeSource& receipt) : source (receipt)
    {
        // Keep each immutable test observation alive for late open-handle reads.
        static std::vector<std::unique_ptr<ref::RuntimeSource>> observations;
        auto copy = std::make_unique<ref::RuntimeSource>();
        copy->absolutePath = source.absolutePath;
        copy->revision = source.revision;
        copy->revision.deviceId = source.revision.deviceId == "1" ? "2" : "1";
        other = copy.get();
        observations.push_back (std::move (copy));
    }
    void mount (bool second)
    {
        rev::unchangedMetadataForTest.store (second ? other : nullptr);
        ctl::probeSourceNow (source);
    }
    ~Device() { rev::unchangedMetadataForTest.store (nullptr); }
    const ref::RuntimeSource& source;
    const ref::RuntimeSource* other;
};

template<class Fn>
void withVersion (const juce::File& root, bool direct, Fn exercise, bool remount = true, int fixtureSeconds = 8)
{
    const auto saved = rev::snapshotFreeBytesForTest.exchange (direct ? 0 : -1);
    struct Restore { juce::int64 value; ~Restore() { rev::snapshotFreeBytesForTest.store (value); } } restore {saved};
    testReferenceVersionSwitch (root, false, false, [&] (auto& c, auto& a, auto& out, int& cursor, auto& feed)
    {
        auto& r = ctl::roleFor (c, {1});
        auto owner = ctl::currentPagesFor (r, {}).tryOpenedPinnedSource();
        require (owner && owner->owner->hasPrivateCopy() != direct, "actual selected reader storage");
        Device device (owner->owner->receipt());
        if (remount) device.mount (true);
        exercise (c, r, device, a, out, cursor, feed);
    }, fixtureSeconds);
}

inline juce::WaitableEvent openingDevice, resumeOpen;
struct ReleaseBlockedOpen
{
    ~ReleaseBlockedOpen() { rev::hashReadHook.store (nullptr); resumeOpen.signal(); }
};

inline void vDirectSwapIsolatesBlockedPost (const juce::File& root)
{
    withVersion (root.getChildFile ("first"), true, [&] (auto& c1, R& r1, Device& d1, auto&, auto&, int&, auto&)
    {
        withVersion (root.getChildFile ("second"), true, [&] (auto&, R& r2, Device& d2, auto&, auto&, int&, auto& feed)
        {
            d1.mount (true);
            rev::hashReadHook.store (+[] {
                openingDevice.signal();
                resumeOpen.wait (10000);
            });
            ReleaseBlockedOpen release;
            Access::claim (r1);
            require (openingDevice.wait (30000), "POST 1 entered its detached read");
            c1.selectA();
            Access::poll (r1);
            d2.mount (true);
            Access::claim (r2);
            auto& t = Access::ticket (r2).value();
            require (t.admitted && !feed (true, false) && t.worker->waitPreparedForTest (t.probe.ticket),
                     "POST 2 prepares before the first open returns");
            Access::prepare (r2);
            require (t.staged && t.worker->waitIdleForTest() && Access::awaitCommit (r2)
                && feed (true, false), "POST 2 publishes and sounds independently");
        }, false);
    }, false);
}

inline void vDirectSwapClaimsOneBankPerPost (const juce::File& root)
{
    vDirectSwapIsolatesBlockedPost (root.getChildFile ("overlap"));
    withVersion (root.getChildFile ("discard"), true, [] (auto& c, R& r, Device& d, auto&, auto&, int&, auto& feed)
    {
        const auto state = c.snapshot();
        auto& spare = Access::spare (r);
        const auto before = spare.openGeneration();
        const auto other = std::find_if (state.versions.begin(), state.versions.end(),
            [&] (const auto& item) { return item.id != state.selectedVersionId; });
        require (other != state.versions.end() && c.selectVersion (other->id), "stage another Version");
        for (int n = 0; n < 8 && !spare.sourceOpen(); ++n)
        { ctl::refreshOnlyFor (r, {}); ctl::waitSourceCheckFor (r, {}); }
        const auto unwanted = spare.openGeneration();
        require (spare.sourceOpen() && unwanted != before && c.selectVersion (state.selectedVersionId), "cancel open standby");
        for (int n = 0; n < 8 && r.snapshot().selectionGeneration != r.requestedGeneration(); ++n)
        { ctl::refreshOnlyFor (r, {}); ctl::waitSourceCheckFor (r, {}); }
        d.mount (true);
        Access::poll (r);
        require (!spare.sourceOpen() && spare.openGeneration() == unwanted + 1, "discarded generation released once");
        auto& t = Access::ticket (r).value();
        require (!feed (true, false) && t.worker->waitPreparedForTest (t.probe.ticket), "prepare original Version");
        Access::prepare (r);
        require (t.staged && t.worker->waitIdleForTest() && Access::awaitCommit (r) && feed (true, false),
                 "same Version adopts the freed bank");
    }, false);
    for (int post = 0; post < 3; ++post)
        withVersion (root.getChildFile (juce::String (post)), post != 2, [post] (auto& c, R& r, auto&, auto&, auto&, int&, auto&)
        {
            for (int n = 0; n < 3; ++n) for (int role : {1, 2, 3}) Access::claim (ctl::roleFor (c, {role}));
            require (Access::serial (r) == (post == 2 ? 0u : 1u)
                && !Access::serial (ctl::roleFor (c, {2})) && !Access::serial (ctl::roleFor (c, {3})), "per-POST V reservation");
            if (post != 2)
            {
                const auto& t = *Access::ticket (r);
                require (t.admitted && t.oldBank == &ctl::currentPagesFor (r, {})
                    && t.standby != t.oldBank, "one detached job and one named destination");
                t.worker->tryCancel (t.probe.ticket, t.probe.identity);
                require (t.worker->waitIdleForTest(), "detached slot returned");
            }
        });
}
inline juce::WaitableEvent verifyingPosition, resumePosition;
inline std::atomic<unsigned> pathChecks {0};
inline void vDirectSwapWaitsAtLatestSeek (const juce::File& root)
{
    withVersion (root, true, [] (auto&, R& r, auto&, auto&, auto&, int& cursor, auto& feed)
    {
        auto& old = ctl::currentPagesFor (r, {});
        const auto heard = Access::heard (r);
        ref::AudioPages::setRenderCopyHookForTest (+[] (ref::AudioPages& p) { p.suspendNormalRead (p.openGeneration()); });
        require (!feed (true, false) && Access::heard (r) == heard, "post-copy suspension restores all A");
        pathChecks.store (0);
        ref::DevicePagePreparation::beforePathCheckForTest.store (+[] {
            if (++pathChecks == 1) { verifyingPosition.signal(); resumePosition.wait (5000); }
        });
        struct Reset { ~Reset() { ref::DevicePagePreparation::beforePathCheckForTest.store (nullptr); } } reset;
        Access::claim (r);
        auto& t = Access::ticket (r).value();
        require (t.admitted && verifyingPosition.wait (30000), "path check in flight");
        require (!feed (true, false), "transport advances inside prepared pages");
        Access::prepare (r);
        resumePosition.signal();
        require (t.worker->waitPreparedForTest (t.probe.ticket) && pathChecks.load() == 1,
                 "one proof covers the complete latest block");
        cursor = 48000 * 7;
        require (!feed (true, false), "seek returns bit-identical A");
        Access::prepare (r);
        require (!t.staged && &ctl::currentPagesFor (r, {}) == &old && Access::heard (r) == heard,
                 "old-position pages cannot stage after seek");
        require (t.worker->waitPreparedForTest (t.probe.ticket), "seek pages prepared");
        Access::prepare (r);
        require (t.staged.has_value(), "new-position pages reach the reserved standby");
    });
}
template<class Feed>
void staged (R& r, const Feed& feed)
{
    Access::claim (r);
    auto& t = Access::ticket (r).value();
    require (!feed (true, false) && t.worker->waitPreparedForTest (t.probe.ticket), "prepare while A sounds");
    const auto until = Access::Clock::now() + std::chrono::seconds (2);
    do { Access::prepare (r); std::this_thread::yield(); } while (!t.staged && Access::Clock::now() < until);
    require (t.staged && t.worker->waitIdleForTest(), "staged pages returned by preparation worker");
}

inline void vDirectSwapOrdersCommitAgainstUserChoice (const juce::File& root)
{
    for (bool first : {true, false}) for (bool blind : {false, true})
        for (int assignment = 0; assignment < (!first && blind ? 2 : 1); ++assignment)
        withVersion (root.getChildFile (juce::String (4 * first + 2 * blind + assignment)), true,
            [=] (auto& c, R& r, auto&, const auto& dry, auto& heard, int& cursor, auto& feed)
        {
            staged (r, feed);
            auto& t = *Access::ticket (r);
            if (first) require (Access::awaitCommit (r), "swap wins");
            if (blind)
            {
                ref::nextBlindSideForTest = assignment;
                require (c.selectVisualSlot (1), "open the Version page before pressing BLIND");
                std::pair<int, int> receipt;
                const bool started = c.startBlind (-22, -6, 0, 0, &receipt);
                if (! started)
                    std::cerr << "Version BLIND rejected: first=" << first << " assignment=" << assignment
                              << " result=" << receipt.first << " actualRuntimeRejectStage=" << receipt.second << '\n';
                require (started, "product BLIND starts");
            }
            else c.selectA();
            require (!Access::commit (r) && !r.outputSelected() && Access::blindActive (r) == blind, "user choice survives");
            require (&ctl::currentPagesFor (r, {}) == (first ? t.standby : t.oldBank), "winner owns publication");
            if (!first && blind)
            {
                auto* const old = t.oldBank;
                auto* const d2 = t.standby;
                const auto d2DeviceGeneration = t.probe.identity.next.generation;
                const auto trial = Access::blindFacts (r);
                require (trial.trialId.isNotEmpty() && trial.assignmentCommitmentSha256.isNotEmpty(),
                    "the started BLIND trial has an anonymous assignment");
                const auto sameTrial = [&] (const auto& facts)
                {
                    return facts.trialId == trial.trialId
                        && facts.assignmentCommitmentSha256 == trial.assignmentCommitmentSha256;
                };
                cursor = 7 * 48000;
                const auto dryWait = [&]
                {
                    const auto position = cursor;
                    feed (true, false);
                    for (int channel = 0; channel < 2; ++channel)
                        require (std::memcmp (dry.getReadPointer (channel, position), heard.getReadPointer (channel),
                            256 * sizeof (float)) == 0, "every BLIND wait block is bit-exact dry A");
                    const auto waiting = Access::blindFacts (r);
                    require (sameTrial (waiting) && !r.outputSelected() && !waiting.activeStimulus
                        && !waiting.stimulusOneAudibleFrames && !waiting.stimulusTwoAudibleFrames,
                        "the same trial waits without V output or credit for either assignment");
                };
                dryWait();
                Access::poll (r); // retire the cancelled normal ticket if possible
                Access::poll (r); // claim for this BLIND session if possible
                const auto begin = Access::Clock::now(), end = begin + std::chrono::seconds (2);
                std::mutex mutex;
                std::condition_variable cadence;
                std::unique_lock<std::mutex> lock (mutex);
                unsigned blocks = 0;
                do
                {
                    // A reservation made after an earlier callback can only be
                    // acknowledged by a later actual callback. Keep both sides alive.
                    dryWait();
                    ++blocks;
                    Access::poll (r);
                    if (&ctl::currentPagesFor (r, {}) != old) break;
                    const auto next = begin + std::chrono::nanoseconds (static_cast<long long> (blocks) * 256000000000LL / 48000);
                    cadence.wait_until (lock, std::min (end, next), [] { return false; });
                } while (Access::Clock::now() < end);
                const auto published = ctl::currentPagesFor (r, {}).tryOpenedPinnedSource();
                const auto newProof = published ? published->owner->openedDevice() : std::nullopt;
                require (Access::Clock::now() < end && &ctl::currentPagesFor (r, {}) == d2
                    && newProof && newProof->generation == d2DeviceGeneration
                    && !r.outputSelected() && Access::blindActive (r) && sameTrial (Access::blindFacts (r)),
                    "only the same BLIND trial adopts the verified D2 within the original deadline");
                for (int stimulus : {1, 2})
                {
                    feed (true, false);
                    require (c.selectBlindStimulus (stimulus), "same trial accepts the source");
                    for (int n = 0; n < 3; ++n) feed (true, false);
                    const auto facts = Access::blindFacts (r);
                    require (sameTrial (facts) && !r.outputSelected() && facts.activeStimulus == stimulus
                        && (stimulus == 1 ? facts.stimulusOneAudibleFrames : facts.stimulusTwoAudibleFrames) > 0,
                        "both sources earn listening time in the same trial");
                }
            }
        }, true, !first && blind ? 10 : 8);
}
inline void vDirectSwapRejectsD2AfterD1Returns (const juce::File& root)
{
    withVersion (root, true, [] (auto&, R& r, Device& d, auto&, auto&, int&, auto& feed)
    {
        staged (r, feed);
        const auto& t = *Access::ticket (r);
        auto& monitor = rev::service();
        require (monitor.deferMonitorForTest (d.source), "hold the verified D2 generation");
        const auto cached = monitor.readVerifiedDevice (d.source);
        require (cached && cached->generation == t.plan.identity.next.generation,
                 "verified monitor reports D2 before the last path proof");
        pathChecks.store (0);
        ref::DevicePagePreparation::beforePathCheckForTest.store (+[] {
            if (pathChecks.fetch_add (1) == 0) rev::unchangedMetadataForTest.store (nullptr);
        });
        struct Reset { ~Reset() { ref::DevicePagePreparation::beforePathCheckForTest.store (nullptr); } } reset;
        const auto until = Access::Clock::now() + std::chrono::seconds (1);
        do { require (!Access::commit (r), "D2 cannot publish over D1"); std::this_thread::yield(); }
        while ((!pathChecks.load() || !t.worker->waitIdleForTest()) && Access::Clock::now() < until);
        require (pathChecks.load() != 0, "D1 returns at the worker's last path proof");
        require (!Access::commit (r) && &ctl::currentPagesFor (r, {}) == t.oldBank,
                 "the fresh path veto leaves D1 as the published bank before a monitor refresh");
        d.mount (false);
        const auto current = monitor.readVerifiedDevice (d.source);
        require (current && current->generation > cached->generation, "monitor publishes the subsequent D1 generation");
        require (!Access::commit (r) && &ctl::currentPagesFor (r, {}) == t.oldBank,
                 "a later verified D1 refuses the prepared D2");
    });
}
#include "ReferenceVReaderRetirementTest.h"

inline void vDirectPressAfterRemount (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device& d, auto&, auto&, int& cursor, auto& feed)
    {
        c.selectA();
        for (int i = 0; i < 4; ++i) feed (true, false);
        auto* old = &ctl::currentPagesFor (r, {});
        const auto serial = Access::serial (r);
        require (rev::service().deferMonitorForTest (d.source), "hold D1 until after the press");
        rev::unchangedMetadataForTest.store (d.other);
        cursor = 7 * 48000;
        require (!old->readyAt (cursor, 256) && !old->needsReplacement(), "unmarked unread D1");
        c.observeTransport (cursor, true, false);
        require (c.requestAudition (1, -22, -6), "one stopped V press before verification");
        d.mount (true);
        feed (true, false);
        c.servicePendingAudition (-22, -6, true);
        Access::poll (r);
        require (Access::ticket (r) && Access::serial (r) == serial + 1, "one press owns one swap");
        feed (true, false);
        const auto until = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::poll (r); c.servicePendingAudition (-22, -6, true); std::this_thread::yield(); }
        while (!r.outputSelected() && Access::Clock::now() < until);
        require (&ctl::currentPagesFor (r, {}) != old && r.outputSelected() && feed (true, false)
            && Access::serial (r) == serial + 1, "same press starts D2");
    }, false);
}

#include "ReferenceVReaderResumeAndPathTest.h"
#include "ReferenceDeviceReadShutdownTest.h"
#include "ReferenceVReaderPauseTest.h"
#include "ReferenceVReaderPublicationRaceTest.h"
#include "ReferenceBlindCallbackGapTest.h"
inline void testVDirectRemountDuringPlayback (const juce::File& root)
{
    withVersion (root, true, [] (auto&, R& r, Device& d, auto&, auto& output, int& cursor, auto& feed)
    {
        const auto gainDb = r.snapshot().appliedGainDb;
        const auto gain = std::pow (10.0, gainDb / 20.0);
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> independent (formats.createReaderFor (juce::File (d.source.absolutePath)));
        require (independent != nullptr, "independent source decoder");
        const auto identity = r.snapshot().playbackIdentity;
        for (bool second : {true, false})
        {
            if (!second) d.mount (false);
            auto& old = ctl::currentPagesFor (r, {});
            const auto serial = Access::serial (r), open = old.openGeneration(), heard = Access::heard (r);
            Access::poll (r);
            auto& t = Access::ticket (r).value();
            require (t.serial == serial + 1 && t.admitted, "product worker claims exactly once");
            require (!feed (true, false) && t.worker->waitPreparedForTest (t.probe.ticket), "A while preparing");
            const auto end = Access::Clock::now() + std::chrono::seconds (2);
            do { Access::poll (r); std::this_thread::yield(); } while (!t.staged && Access::Clock::now() < end);
            require (t.staged && t.worker->waitIdleForTest(), "standby staged before publication");
            auto* target = t.standby;
            cursor = second ? 48000 * 7 : 48000;
            require (!target->readyAt (cursor, 256) && !feed (true, false) && Access::heard (r) == heard,
                     "seek into uncached pages keeps every sample of A");
            do { Access::poll (r); std::this_thread::yield(); }
            while (&ctl::currentPagesFor (r, {}) != target && Access::Clock::now() < end);
            require (&ctl::currentPagesFor (r, {}) == target, "same Version published");
            do { Access::poll (r); std::this_thread::yield(); }
            while (Access::ticket (r) && Access::Clock::now() < end);
            require (!Access::ticket (r) && old.openGeneration() == open + 1 && !old.sourceOpen()
                && Access::serial (r) == serial + 1, "one commit and one actual retirement");
            for (int n = 0; n < 3; ++n) require (feed (true, false), "Version resumes without a press");
            std::vector<float> expected;
            require (r.snapshot().playbackIdentity == identity && r.snapshot().appliedGainDb == gainDb
                && ref::readReferenceProbe (*independent, cursor - 256, 256, 48000, 2, expected), "identity and gain retained");
            for (int f = 0; f < 256; ++f) for (int ch = 0; ch < 2; ++ch)
                require (std::abs (output.getSample (ch, f) - expected[2 * f + ch] * gain) < 1.e-4, "aligned Version PCM");
        }
    });
}
}
#include "ReferenceVReaderSwapDispatch.h"
#endif
