#include "ProductPair.h"
#include "ProductDenseSweepModel.h"
#include "ProductStoppedCadenceRegistryV2.h"
#include "OwnPluginClocks.h"
#include "ConfirmedDeviceBuffer.h"
#include "ProductAdmissionDiag.h"
#include "ProductBuildMismatchNotice.h"
#include "HyphaBuildIdentity.h"
#include "../HyphaModuleOwned.h"
#include <mutex>
#include <map>
#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <unistd.h>
#endif
namespace hypha::signal_product
{
// Implemented by POST's Rust static library. The factory, owner and both
// native ports remain inside POST, including during revoke and retirement.
extern "C" KirinSignalTrialOwner* kirin_hypha_product_prepare_diagnostic_v1 (
    const PreparedRun*, std::uint32_t, std::int16_t, std::uint8_t, const ProgramSpec*, std::uint32_t, std::uint8_t, std::uint8_t*) noexcept;
CubaseGeometryProof compareCubaseStoppedGeometry (const CubaseGeometryRegistrationV1& a,
    const CubaseGeometryRegistrationV1& z, const CubasePairedRouteEvidenceV1& proof, Word now) noexcept
{
    const auto& pre = a.observation;
    const auto& post = z.observation;
    if (! stageCubaseGeometryRegistration (a.endpoint, pre) || ! stageCubaseGeometryRegistration (z.endpoint, post)
        || a.endpoint.post || z.endpoint.post != 1 || ! sameHost (a.endpoint.host, z.endpoint.host)
        || std::strcmp (a.endpoint.project, z.endpoint.project) || std::strcmp (a.endpoint.build, z.endpoint.build)
        || ! std::strcmp (a.endpoint.instance, z.endpoint.instance))
        return CubaseGeometryProof::rejected;
    const auto fresh = [now] (Word when) { return when && now >= when && now - when < 100000000; };
    const auto spanValid = [&] (const ObservedStoppedGeometryV1& side) {
        return side.prepare && side.clockEpoch && side.clockSource == 1
            && side.hostContinuousTimeValid && side.blockMode == CubaseSchedulingMode::realtime
            && side.rate >= 8000 && side.rate <= 384000 && side.frames && side.frames <= 4096
            && (side.channels == 1 || side.channels == 2) && (side.precision == 32 || side.precision == 64)
            && side.endRender > side.firstRender && fresh (side.observedAt)
            && side.endRender - side.firstRender == side.frames * ObservedStoppedGeometryV1::requiredBlocks;
    };
    if (! proof.pid || pre.pid != proof.pid || post.pid != proof.pid || ! proof.pairEpoch
        || ! proof.preSerial || ! proof.postSerial || proof.preSerial == proof.postSerial
        || ! proof.sharedClockOrigin || ! proof.verifiedBundles || ! proof.orderedNativePair
        || ! fresh (proof.observedAt) || proof.orderedBegin != pre.firstRender
        || proof.orderedEnd != pre.endRender
        || proof.prePrepare != pre.prepare || proof.postPrepare != post.prepare
        || proof.preClockEpoch != pre.clockEpoch || proof.postClockEpoch != post.clockEpoch
        || ! spanValid (pre) || ! spanValid (post)
        || pre.rate != post.rate || pre.frames != post.frames
        || pre.channels != post.channels || pre.precision != post.precision
        || pre.stoppedPosition != post.stoppedPosition
        || pre.firstRender != post.firstRender || pre.endRender != post.endRender)
        return CubaseGeometryProof::rejected;
    // Like the existing absolute AU route, unknown topology can be
    // distinguished as one-shot. It must not fabricate a quiet master
    // witness or produce a reusable proof. Both outcomes are diagnostic.
    if (! proof.preRoute && ! proof.postRoute && ! proof.preTopology && ! proof.postTopology)
        return CubaseGeometryProof::oneShotObservedOnly;
    if (proof.preRoute != 1 || proof.postRoute != 1 || ! proof.preTopology
        || proof.preTopology != proof.postTopology || ! proof.independentDownstreamQuiet
        || proof.downstreamBegin > pre.firstRender || proof.downstreamEnd < pre.endRender)
        return CubaseGeometryProof::rejected;
    return CubaseGeometryProof::observedOnly;
}
namespace
{
using Slot = local_blind::RtPublicationSlot<ProductPair>;
struct Participant
{
    EndpointIdentity identity;
    Word assignment {};
    Word hostEvidenceAt {}, boundaryWaiting {};
    std::uint32_t witness {};
    NativeResult recent {};
    RunSpec lastRequest {}; // only for comparing the next explicitly chosen program
    WitnessObservation previousTrip {};
    // Non-reused serials bind identity, process, build and prepared format. Never persisted.
    struct Passed {
        Word pre {}, generation {}, plan {}, boundary {}, action {};
        WitnessBank::Epochs epochs {};
    } passed {};
    FilePart recentFile {}, readFile {};
    SignalFile recentSignal {}, readSignal {}; std::unique_ptr<NativeDenseSweep> recentDense{}, readDense{};
    std::unique_ptr<NativeAddedPoints> recentAdded{}, readAdded{};
};
struct ProductSignalRegistry
{
    std::mutex mutex;
    Word next {};
    std::map<Word, Participant> members;
    WitnessBank bank; BuildMismatchNotice rejectedBuild;
    OwnPluginClocks ownClocks;
    StoppedOwner owner;
    void expireOwner (Word now)
    {
        owner.expire (now, [&] (Word run) {
            for (auto& slot : slots)
                if (auto* p = slot.control(); p && p->prepared.pair.run == run) p->revoke (WaitCause::ownerExpired);
        });
    }
    StoppedCadenceRegistryV2 stoppedCadence;
    // The last places are for the next take of a measurement that has started: it needs one
    // beside its own, and the one before may still be winding up. No new pair gets them.
    static constexpr std::size_t nextTakePlaces = 2;
    std::array<Slot, 64 + nextTakePlaces> slots;
    bool roomForAnotherPair() const noexcept
    {
        std::size_t open = 0;
        for (std::uint32_t i = 0; i < slots.size(); ++i) open += ! slots[i].hasStorage() && ! reservedStageSlot (i);
        return open > nextTakePlaces;
    }
#include "ProductRegistryStop.h"
    Word fresh() noexcept { return next == UINT64_MAX ? 0 : ++next; }
#include "ProductRegistryCollect.h"
    void clearProofsFor (const char* project) noexcept
    {
        for (auto& [serial, member] : members)
        {
            (void) serial;
            const auto source = members.find (member.passed.pre);
            if (! std::strcmp (member.identity.project, project)
                || (source != members.end() && ! std::strcmp (source->second.identity.project, project)))
                member.passed = {};
        }
    }
#include "ProductRegistryPeerDiag.h"
    Word registerEndpoint (const EndpointIdentity& id)
    {
        if (id.post > 1 || (! observed (id.host) && ! monitorOnly (id)) || ! complete (id.build)
            || ! complete (id.instance) || ! complete (id.project)
            || std::strlen (HYPHA_SOURCE_COMMIT) != 40
            || id.process != static_cast<std::uint32_t> (
               #if JUCE_WINDOWS
                  _getpid()
               #else
                  getpid()
               #endif
               )) return 0;
        if (std::strcmp (id.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString))
        { if (! id.post) rejectedBuild.remember (id.project, id.instance, live_compare::callbackWallNanos()); return admission_diag::reject ("PAIR_BUILD_MISMATCH"); }
        if (! id.post) rejectedBuild.clear (id.project, id.instance);
        const auto serial = fresh();
        if (! serial) return 0;
        if (!id.post)
            for (const auto& [serialKey, member] : members)
                if (!member.identity.post && !std::strcmp (member.identity.instance, id.instance)
                    && !std::strcmp (member.identity.project, id.project))
                    for (auto& s : slots)
                        if (auto* pair = s.control(); pair && pair->owns (serialKey)) pair->revoke (WaitCause::detached);
        clearProofsFor (id.project);
        const auto cell = bank.install (serial, static_cast<std::uint8_t> (id.route), id.post != 0);
        if (cell == WitnessBank::missing) return 0;
        try { members.emplace (serial, Participant { id, 0, 0, 0, cell }); }
        catch (...) { bank.remove ({ cell, serial }); throw; }
        for (auto& s : slots)
            if (auto* pair = s.control()) pair->admit (id, { cell, serial });
        return serial;
    }
    Word preparePair (Word token, const RunSpec& spec)
    {
        releaseCancelledStageAssignments();
        if (! spec.pair || ! spec.plan || ! spec.revision || ! complete (spec.project)
            || ! complete (spec.preId) || spec.automatic > 1
            || spec.peakCentidB > 0 || spec.peakCentidB < -6000) return admission_diag::reject ("PAIR_SPEC");
        auto post = members.find (token);
        if (post == members.end() || ! post->second.identity.post || ! observed (post->second.identity.host))
            return admission_diag::reject ("PAIR_POST");
        const auto& z = post->second.identity;
        auto pre = members.end();
        for (auto it = members.begin(); it != members.end(); ++it)
        {
            const auto& a = it->second.identity;
            if (a.post)
            {
                if (it != post && ! std::strcmp (a.instance, z.instance)
                    && ! std::strcmp (a.project, z.project)) return admission_diag::reject ("PAIR_DUPLICATE_POST");
                continue;
            }
            if (std::strcmp (a.instance, spec.preId) || std::strcmp (a.project, spec.project)) continue;
            if (pre != members.end()) return admission_diag::reject ("PAIR_DUPLICATE_PRE"); // ambiguous PRE, even if one is busy
            pre = it;
        }
        if (pre == members.end() && rejectedBuild.recent (spec.project, spec.preId, live_compare::callbackWallNanos())) return admission_diag::reject ("PAIR_BUILD_MISMATCH");
        if (post->second.assignment || post->second.recent.receipt || (pre != members.end() && pre->second.assignment))
            return admission_diag::reject ("PAIR_MISSING_OR_BUSY"); // another comparison holds one of them
        // The chosen PRE no longer announces itself (bypassed, not processed or gone).
        if (pre == members.end()) return admission_diag::reject ("PAIR_PRE_ABSENT");
        const auto proof = post->second.passed;
        post->second.passed = {}; // consume exactly once, including on prepare failure
        const auto& a = pre->second.identity;
        admission_diag::observedPre (a);
        // The request already resolved the exact selected PRE by its own
        // project and instance. POST's local project is a storage identity,
        // not another source-selection rule.
        if (! sameHost (a.host, z.host) || ! std::strcmp (a.instance, z.instance)
            || std::strcmp (a.build, z.build) || a.process != z.process) return admission_diag::reject ("HOST_FORMAT_OR_IDENTITY");
        WitnessBank::Group witnesses;
        witnesses.relative = a.host.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR;
        for (const auto& [serial, member] : members)
            addStoppedObserver (witnesses, a, z, token, member.identity, {member.witness, serial}, pre->first);
        // Unknown on both ends is a one-session route, never a reusable
        // qualification. Mixed generations and known non-track roles stop.
        if (a.route != z.route || a.topology != z.topology
            || ! (a.route == 1 || (a.route == 0 && ! a.topology))) return admission_diag::reject ("ROUTE");
        const auto& prior = post->second.lastRequest;
        const bool sameProgram = prior.revision == spec.revision && prior.automatic == spec.automatic
            && prior.peakCentidB == spec.peakCentidB
            && (spec.automatic ? spec.peakCentidB == 0 :
                prior.program.id == spec.program.id && prior.program.seed == spec.program.seed
                && prior.program.hz == spec.program.hz && prior.program.peak == spec.program.peak
                && prior.program.frames == spec.program.frames && prior.program.repeats == spec.program.repeats
                && prior.program.wave == spec.program.wave && prior.program.purpose == spec.program.purpose
                && prior.program.digest == spec.program.digest);
        witnesses.epochs = proof.epochs;
        const bool repeated = a.route == 1 && a.topology && z.wired == 1 && sameProgram && proof.pre == pre->first
            && proof.generation == spec.pair && proof.plan == spec.plan && proof.action && proof.boundary
            && bank.observation (witnesses, proof.boundary - 1, proof.boundary, live_compare::callbackWallNanos())
                == witnesses.expected();
        if (! repeated) witnesses.epochs = {};
        if (! roomForAnotherPair()) return admission_diag::reject ("PAIR_NO_SLOT");
        for (std::uint32_t i = 0; i < slots.size(); ++i)
        {
            auto& slot = slots[i];
            if (slot.hasStorage() || reservedStageSlot (i)) continue;
            const PreparedRun prepared { { a, z, spec.pair, fresh(), spec.plan, fresh(), fresh() }, fresh() };
            if (! prepared.preparation) return admission_diag::reject ("PAIR_GENERATIONS");
            auto trial = std::make_unique<ProductPair> (prepared, pre->first, token, i, bank, witnesses);
            trial->bindPreviousTrip (post->second.previousTrip);
            if (repeated) trial->bindContinuity (proof.boundary);
            std::uint8_t rustReason {};
            std::shared_ptr<KirinSignalTrialOwner> trialOwner (
                kirin_hypha_product_prepare_diagnostic_v1 (&prepared, sizeof (PreparedRun), spec.peakCentidB, spec.automatic,
                    &spec.program, sizeof (ProgramSpec), repeated ? 1 : 0, &rustReason),
                kirin_hypha_signal_trial_destroy);
            if (! trialOwner || ! trial->prepareBoth (std::move (trialOwner)) || ! slot.publish (std::move (trial)))
            {
                static constexpr const char* reasons[] { "OWNER", "OWNER_IDENTITY", "OWNER_ROUTE",
                    "OWNER_OBSERVATION", "HOST", "FORMAT", "FAMILY", "TOO_MANY_MUTED" };
                return admission_diag::reject (rustReason < std::size (reasons) ? reasons[rustReason] : reasons[0]);
            }
            post->second.lastRequest = spec;
            pre->second.assignment = post->second.assignment = prepared.pair.run;
            return prepared.pair.run;
        }
        return admission_diag::reject ("PAIR_NO_SLOT");
    }
};
ProductSignalRegistry& registry()
{
    static ModuleOwned<ProductSignalRegistry> instance;
    return *instance;
}
template <typename F> Word locked (F&& f) noexcept
{
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    const struct Timed
    {
        std::chrono::steady_clock::time_point begin { std::chrono::steady_clock::now() };
        Timed() { inRegistryCallForTest = true; }
        ~Timed()
        {
            inRegistryCallForTest = false;
            const auto us = static_cast<unsigned> (std::chrono::duration_cast<std::chrono::microseconds> (
                std::chrono::steady_clock::now() - begin).count());
            auto seen = registryLongestForTestUs.load();
            while (us > seen && ! registryLongestForTestUs.compare_exchange_weak (seen, us)) {}
        }
    } timed;
#endif
    try
    {
        auto& reg = registry();
        std::array<std::unique_ptr<ProductPair>, std::tuple_size_v<decltype (reg.slots)>> retired;
        Word result {};
        {
            std::lock_guard<std::mutex> lock (reg.mutex);
            reg.clearStoppedProofs();
            result = f (reg);
            for (std::size_t i = 0; i < reg.slots.size(); ++i)
                if (auto* p = reg.slots[i].retiredControl(); p && p->retirementFinished())
                    retired[i] = reg.slots[i].takeRetired();
        }
        return result;
    }
    catch (...) { return 0; }
}
Word registerEndpoint (const EndpointIdentity* id) noexcept
{
    return locked ([&] (auto& r) -> Word { return id ? r.registerEndpoint (*id) : 0; });
}
Word preparePair (Word token, const RunSpec* spec) noexcept
{
    return locked ([&] (auto& r) -> Word { return spec ? r.preparePair (token, *spec) : 0; });
}
std::uint32_t acquireTrial (Word token, EndpointLease* result) noexcept
{
    return locked ([&] (auto& r) -> Word {
        if (! token || ! result || ! r.members.count (token)) return 0;
        for (auto& slot : r.slots)
            if (auto* p = slot.control(); p && p->owns (token) && ! p->abandonedStage())
            {
                *result = { token, p->prepared.pair.run, p->index, p->actionId() };
                return 1;
            }
        return 0;
    }) != 0;
}
std::uint32_t publish (const EndpointLease* l) noexcept
{
    return locked ([&] (auto& r) -> Word {
        if (! l || l->slot >= r.slots.size()) return 0;
        auto* p = r.slots[l->slot].control();
        return p && p->matches (*l) && p->publishBoth (l->serial);
    }) != 0;
}
template <typename Sample>
std::uint32_t process (const EndpointLease* l, const NativeBlockFacts* f, Sample* a, Sample* b) noexcept
{
    auto& slots = registry().slots;
    std::uint32_t result = passive;
    if (l && f && l->slot < slots.size())
        slots[l->slot].withRealtime ([&] (ProductPair& p) { result = p.render (*l, *f, a, b); });
    return result;
}
void revoke (const EndpointLease* l) noexcept
{
    auto& slots = registry().slots;
    if (! l || l->slot >= slots.size() || ! l->action) return;
    // Rare RT invalidation, fixed bound. The two-slot overlap shares a
    // cancellation flag. A recycled slot or newer press cannot match.
    const auto cancel = [&] (ProductPair& p) {
        if (p.sameAction (*l)) p.revoke (l->serial == p.preToken ? WaitCause::preSide : WaitCause::released);
    };
    slots[l->slot].withRealtime (cancel);
    for (auto& s : slots) if (&s != &slots[l->slot]) s.withRealtime (cancel);
}
std::uint32_t control (const EndpointLease* l, std::uint32_t op, Word generation, Word seq, Status* out) noexcept
{
    bool stoppedEarly = false;
    if (l && out && l->slot < registry().slots.size() && op == stop && generation && generation == l->action)
    {
        auto& reg = registry();
        bool marked = false;
        for (auto& slot : reg.slots) slot.withRealtime ([&] (ProductPair& p) {
            if (p.sameAction (*l)) { if (!marked) marked = reg.markStoppedProof (generation); p.userStop(); stoppedEarly = true; }
        });
        if (stoppedEarly && marked) return 1;
    }
    return locked ([&] (auto& r) -> Word {
        if (! l || ! out || l->slot >= r.slots.size()) return 0;
        if (op == stop && generation && generation == l->action)
        {
            bool found = stoppedEarly;
            for (auto& entry : r.members)
                if (entry.second.passed.action == generation) entry.second.passed = {};
            for (auto& slot : r.slots)
                if (auto* member = slot.control(); member && member->sameAction (*l))
                {
                    member->userStop();
                    found = true;
                }
            return found ? 1 : 0;
        }
        auto* p = r.slots[l->slot].control();
        if (!p || !p->matches (*l)) return 0;
        const auto now = live_compare::callbackWallNanos();
        r.expireOwner (now);
        if (op == press)
            return r.owner.press (l->run, now, [&] { return p->control (l->serial, op, generation, seq, *out); });
        const auto member = r.members.find (l->serial);
        if (op == inspect && p->live() && member != r.members.end() && member->second.boundaryWaiting == l->run)
        {
            *out = {}; out->generation = l->action; out->available = 1; out->started = 1;
            return 1; // no ready, no new press, no renewal of the deadline
        }
        if (!p->control (l->serial, op, generation, seq, *out)) return 0;
        if (op == inspect && l->serial == p->postToken)
        {
            if (p->ownerCurrent (now)) r.owner.advance (l->run, l->run, now);
            if (r.owner.blocks (l->run)) { out->ready = 0; out->otherMeasurement = 1; }
        }
        return 1;
    }) != 0;
}
void detach (Word token) noexcept
{
    locked ([&] (auto& r) {
        for (auto& s : r.slots)
            if (auto* p = s.control())
            {
                if (p->owns (token)) { p->detach (token); r.owner.advance (p->prepared.pair.run, 0, 0); }
                else if (p->requiresWitness (token)) { r.noteLeaving (*p, token); p->revoke (WaitCause::peersChanged); }
            }
        const auto it = r.members.find (token);
        if (it != r.members.end())
        {
            r.clearProofsFor (it->second.identity.project);
            r.bank.remove ({ it->second.witness, token });
            r.members.erase (it);
        }
        r.retireOrphanedStages();
        r.collectRetired();
        return 1;
    });
}
void collectRetired() noexcept
{
    locked ([] (auto& r) {
        r.ownClocks.look (r.members, r.bank, live_compare::callbackWallNanos());
        r.collectRetired();
        return 1;
    });
}
std::uint32_t witnessIndex (Word token) noexcept
{
    return static_cast<std::uint32_t> (locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (token);
        return it == r.members.end() ? WitnessBank::missing : it->second.witness;
    }));
}
std::uint32_t readResult (Word token, NativeResult* out, std::uint32_t size) noexcept
{
    if (! out || size != sizeof (NativeResult)) return 0;
    return static_cast<std::uint32_t> (locked ([&] (auto& r) -> Word {
        auto it = r.members.find (token);
        if (it == r.members.end() || ! it->second.identity.post || ! it->second.recent.receipt) return 0;
        *out = it->second.recent;
        it->second.recent = {};
        it->second.readFile = std::move (it->second.recentFile);
        it->second.readSignal = std::move (it->second.recentSignal); it->second.readDense=std::move(it->second.recentDense);
        it->second.readAdded = std::move (it->second.recentAdded);
        return 1;
    }));
}
void observeInput (Word token, std::uint32_t index, const NativeBlockFacts* f, std::uint8_t input) noexcept
{
    // A reporting endpoint exists: even an explicit zero here is an
    // invalid report. Only the registry can establish structural absence.
    if (f) registry().bank.observe ({ index, token }, *f, static_cast<WitnessObservation> (input));
}
#include "ProductRegistryHostEvidence.h"
#include "ProductRegistryReobserve.h"
const SignalBridgeV1 api {
    bridgeVersion, sizeof (SignalBridgeV1), sizeof (EndpointIdentity), sizeof (NativeBlockFacts),
    sizeof (RunSpec), sizeof (EndpointLease), sizeof (Status),
    registerEndpoint, preparePair, acquireTrial, publish, process<float>, process<double>,
    control, revoke, detach, collectRetired, witnessIndex, readResult, observeInput, observeHost,
    reobserve
};
}
#include "ProductRegistryFileRead.h"
#include "ProductRegistryDenseRead.h"
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
void resetOwnPluginClocksForTest() noexcept
{
    locked ([] (auto& r) { r.ownClocks.resetForTest(); ownPluginClocksNote.store (0); return 1; });
}
#endif
}
extern "C" HYPHA_SIGNAL_EXPORT const hypha::signal_product::SignalBridgeV1*
kirin_hypha_product_signal_v1() noexcept
{
    return &hypha::signal_product::api;
}
extern "C" HYPHA_SIGNAL_EXPORT std::uint32_t kirin_hypha_product_own_clocks_v1() noexcept
{
    return hypha::signal_product::registry().ownClocks.separate() ? 1 : 0;
}
extern "C" HYPHA_SIGNAL_EXPORT void kirin_hypha_product_pre_finish_v1 (
    const hypha::signal_product::EndpointLease* lease, const hypha::signal_product::NativeBlockFacts* block,
    std::uint32_t size) noexcept
{
    using namespace hypha::signal_product;
    if (! lease || ! block || size != sizeof (*block) || ! lease->serial || ! lease->run) return;
    auto& slots = registry().slots;
    if (lease->slot >= slots.size()) return;
    slots[lease->slot].withRealtime ([&] (ProductPair& pair) {
        pair.preCallbackFinished (*lease, *block);
    });
}
#include "ProductStoppedCadenceRegistryEntryV2.h"
#include "ProductConfirmedBufferEntryV1.h"
