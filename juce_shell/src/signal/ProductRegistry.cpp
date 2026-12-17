#include "ProductPair.h"
#include "ProductAdmissionDiag.h"
#include "HyphaBuildIdentity.h"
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
    std::uint32_t witness {};
    NativeResult recent {};
    RunSpec lastRequest {}; // only for comparing the next explicitly chosen program
    WitnessObservation previousTrip {};
    // Non-reused serials bind immutable PRE/POST identity, project, process,
    // build, prepare epoch, device, buffer and route. Never persisted.
    struct Passed {
        Word pre {}, generation {}, plan {}, boundary {}, action {};
        WitnessBank::Epochs epochs {};
    } passed {};
    FilePart recentFile {}, readFile {};
};
struct ProductSignalRegistry
{
    std::mutex mutex;
    Word next {};
    std::map<Word, Participant> members;
    WitnessBank bank;
    std::array<Slot, 64> slots;
    Word fresh() noexcept { return next == UINT64_MAX ? 0 : ++next; }
    void collectRetired()
    {
        for (auto& s : slots)
        {
            if (auto* pair = s.control(); pair && pair->service())
            {
                // A retired owner is already mute-released. Hold that owner
                // until POST has consumed the previous point: bounded storage,
                // no overlapping transitions, and no dropping earlier points.
                const auto receiver = members.find (pair->postToken);
                if (pair->live() && receiver != members.end() && receiver->second.recent.receipt) continue;
                Word nextRun {};
                if (pair->live() && members.count (pair->preToken) && members.count (pair->postToken))
                    for (std::uint32_t i = 0; i < slots.size(); ++i)
                    {
                        if (slots[i].hasStorage()) continue;
                        const auto run = fresh(), take = fresh();
                        auto nextPair = pair->nextStage (run, take, i);
                        if (nextPair && slots[i].publish (std::move (nextPair))) nextRun = run;
                        break;
                    }
                // Keep the returned pilot addressable for Stop and the
                // separate body confirmation, without granting output.
                if (pair->waitingForBody() && pair->live()) continue;
                if (receiver != members.end() && receiver->second.assignment == pair->prepared.pair.run)
                    receiver->second.previousTrip = pair->terminalTrip();
                if (pair->live())
                {
                    const auto post = members.find (pair->postToken);
                    NativeResult result {};
                    FilePart file;
                    if (post != members.end() && post->second.assignment == pair->prepared.pair.run
                        && pair->readResult (result, file) && result.run == post->second.assignment
                        && result.receipt == pair->prepared.pair.take && result.plan == pair->prepared.pair.plan
                        && result.generation == pair->prepared.pair.generation && pair->live())
                    {
                        auto& member = post->second;
                        member.recent = result;
                        member.recentFile = std::move (file);
                        // A terminal AUTO report can only cross the handoff
                        // after the last safety stage and an uninterrupted
                        // verified route. A missing observation (CPU timing,
                        // independent control, etc.) is NOT a failed stage.
                        // Reject inconsistent counts; never grant a second
                        // explicit start or resurrect a closed action here.
                        const bool finishedAuto = member.lastRequest.automatic && result.session
                            && result.finished == 1 && result.total && result.total <= 16384u
                            && result.measured && result.measured <= result.total
                            && result.missing == result.total - result.measured;
                        // A SIGNAL record only exists for Schedule::Finished
                        // with this owner, recipe, route and exact last receipt.
                        // Never infer a pass from a missing/partial reading
                        // just because the three captures were delivered.
                        const auto k = result.kind;
                        const bool confirmed = (k == 3 && result.count == 1)
                            || (result.count == 3
                                && (k == 1 || k == 2 || k == 4 || k == 5 || k == 6 || k == 7
                                    || k == 9 || k == 11 || (k == 15 && result.qualifier)
                                    || k == 27 || k == 40 || k == 41 || k == 42));
                        const bool finishedSignal = ! member.lastRequest.automatic && ! result.session
                            && confirmed && result.count == member.lastRequest.program.repeats;
                        if (! nextRun && (finishedAuto || finishedSignal)
                            && pair->verifiedThrough() && pair->live())
                            member.passed = { pair->preToken, result.generation, result.plan,
                                              pair->verifiedThrough(), pair->actionId(), pair->proofEpochs() };
                    }
                }
                for (auto& member : members)
                    if (member.second.assignment == pair->prepared.pair.run)
                        member.second.assignment = nextRun;
                s.retire();
            }
            s.collect();
        }
    }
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
    Word registerEndpoint (const EndpointIdentity& id)
    {
        if (id.post > 1 || ! observed (id.host) || ! complete (id.build)
            || ! complete (id.instance) || ! complete (id.project)
            || std::strcmp (id.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString)
            || std::strlen (HYPHA_SOURCE_COMMIT) != 40
            || id.process != static_cast<std::uint32_t> (
               #if JUCE_WINDOWS
                  _getpid()
               #else
                  getpid()
               #endif
               )) return 0;
        const auto serial = fresh();
        if (! serial) return 0;
        for (const auto& item : members)
        {
            const auto& peer = item.second.identity;
            if (id.post == peer.post && ! std::strcmp (peer.instance, id.instance)
                && ! std::strcmp (peer.project, id.project))
                for (auto& s : slots)
                    if (auto* pair = s.control(); pair && pair->owns (item.first)) pair->revoke();
        }
        clearProofsFor (id.project);
        // A new observer changes the set on which a quiet verdict relies.
        // Re-qualify instead of silently measuring against a stale topology.
        for (auto& s : slots)
            if (auto* pair = s.control(); pair && (! std::strcmp (pair->prepared.pair.pre.project, id.project)
                                                || ! std::strcmp (pair->prepared.pair.post.project, id.project)))
                pair->revoke();
        const auto cell = bank.install (serial);
        if (cell == WitnessBank::missing) return 0;
        try { members.emplace (serial, Participant { id, 0, cell }); }
        catch (...) { bank.remove ({ cell, serial }); throw; }
        return serial;
    }
    Word preparePair (Word token, const RunSpec& spec)
    {
        if (! spec.pair || ! spec.plan || ! spec.revision || ! complete (spec.project)
            || ! complete (spec.preId) || spec.automatic > 1
            || spec.peakCentidB > 0 || spec.peakCentidB < -6000) return admission_diag::reject ("PAIR_SPEC");
        auto post = members.find (token);
        if (post == members.end() || ! post->second.identity.post) return admission_diag::reject ("PAIR_POST");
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
        if (pre == members.end() || pre->second.assignment || post->second.assignment || post->second.recent.receipt) return admission_diag::reject ("PAIR_MISSING_OR_BUSY");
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
        {
            if (serial == token || serial == pre->first) continue;
            const auto& w = member.identity;
            if (w.process != a.process
                || (std::strcmp (w.project, a.project) && std::strcmp (w.project, z.project))) continue;
            if (! sameHost (a.host, w.host) || ! std::strcmp (w.instance, a.instance)
                || ! std::strcmp (w.instance, z.instance)) return admission_diag::reject ("HOST_WITNESS_OR_IDENTITY");
            witnesses.observed.emplace_back (member.witness, serial);
            // Only a different, live master-track input can provide the
            // required downstream assertion. An arbitrary quiet track cannot.
            if (w.post && w.route == 2 && a.route == 1 && z.route == 1 && w.topology
                && w.topology == a.topology && w.topology == z.topology)
                witnesses.master = true;
        }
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
        const bool repeated = a.route == 1 && a.topology && sameProgram && proof.pre == pre->first
            && proof.generation == spec.pair && proof.plan == spec.plan && proof.action && proof.boundary
            && bank.observation (witnesses, proof.boundary - 1, proof.boundary, live_compare::callbackWallNanos())
                == witnesses.expected();
        if (! repeated) witnesses.epochs = {};
        for (std::uint32_t i = 0; i < slots.size(); ++i)
        {
            auto& slot = slots[i];
            if (slot.hasStorage()) continue;
            const PreparedRun prepared { { a, z, spec.pair, fresh(), spec.plan, fresh(), fresh() }, fresh() };
            if (! prepared.preparation) return admission_diag::reject ("PAIR_GENERATIONS");
            auto trial = std::make_unique<ProductPair> (prepared, pre->first, token, i, bank, witnesses);
            trial->bindPreviousTrip (post->second.previousTrip);
            if (repeated) trial->bindContinuity (proof.boundary);
            std::uint8_t rustReason {};
            std::shared_ptr<KirinSignalTrialOwner> owner (
                kirin_hypha_product_prepare_diagnostic_v1 (&prepared, sizeof (PreparedRun), spec.peakCentidB, spec.automatic,
                    &spec.program, sizeof (ProgramSpec), repeated ? 1 : 0, &rustReason),
                kirin_hypha_signal_trial_destroy);
            if (! owner || ! trial->prepareBoth (std::move (owner)) || ! slot.publish (std::move (trial)))
            {
                static constexpr const char* reasons[] { "OWNER", "OWNER_IDENTITY", "OWNER_ROUTE",
                    "OWNER_OBSERVATION", "HOST", "FORMAT", "FAMILY" };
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
    static ProductSignalRegistry instance;
    return instance;
}
template <typename F> Word locked (F&& f) noexcept
{
    try
    {
        auto& reg = registry();
        std::lock_guard<std::mutex> lock (reg.mutex);
        return f (reg);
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
            if (auto* p = slot.control(); p && p->owns (token))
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
    const auto cancel = [&] (ProductPair& p) { if (p.sameAction (*l)) p.revoke(); };
    slots[l->slot].withRealtime (cancel);
    for (auto& s : slots) if (&s != &slots[l->slot]) s.withRealtime (cancel);
}
std::uint32_t control (const EndpointLease* l, std::uint32_t op, Word generation, Word seq, Status* out) noexcept
{
    return locked ([&] (auto& r) -> Word {
        if (! l || ! out || l->slot >= r.slots.size()) return 0;
        if (op == stop && generation && generation == l->action)
        {
            bool found = false;
            for (auto& entry : r.members)
                if (entry.second.passed.action == generation) entry.second.passed = {};
            for (auto& slot : r.slots)
                if (auto* member = slot.control(); member && member->sameAction (*l))
                {
                    member->revoke();
                    found = true;
                }
            return found ? 1 : 0;
        }
        auto* p = r.slots[l->slot].control();
        return p && p->matches (*l) && p->control (l->serial, op, generation, seq, *out);
    }) != 0;
}
void detach (Word token) noexcept
{
    locked ([&] (auto& r) {
        for (auto& s : r.slots)
            if (auto* p = s.control())
            {
                if (p->owns (token)) p->detach (token);
                else if (p->requiresWitness (token)) p->revoke();
            }
        const auto it = r.members.find (token);
        if (it != r.members.end())
        {
            r.clearProofsFor (it->second.identity.project);
            r.bank.remove ({ it->second.witness, token });
            r.members.erase (it);
        }
        r.collectRetired();
        return 1;
    });
}
void collectRetired() noexcept
{
    locked ([] (auto& r) { r.collectRetired(); return 1; });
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
        return 1;
    }));
}
void observeInput (Word token, std::uint32_t index, const NativeBlockFacts* f, std::uint8_t input) noexcept
{
    // A reporting endpoint exists: even an explicit zero here is an
    // invalid report. Only the registry can establish structural absence.
    if (f) registry().bank.observe ({ index, token }, *f, static_cast<WitnessObservation> (input));
}
const SignalBridgeV1 api {
    bridgeVersion, sizeof (SignalBridgeV1), sizeof (EndpointIdentity), sizeof (NativeBlockFacts),
    sizeof (RunSpec), sizeof (EndpointLease), sizeof (Status),
    registerEndpoint, preparePair, acquireTrial, publish, process<float>, process<double>,
    control, revoke, detach, collectRetired, witnessIndex, readResult, observeInput
};
}
FilePart takeFilePart (Word serial) noexcept
{
    FilePart output;
    locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (serial);
        if (it != r.members.end() && it->second.identity.post) output = std::move (it->second.readFile);
        return 1;
    });
    return output;
}
}
extern "C" HYPHA_SIGNAL_EXPORT const hypha::signal_product::SignalBridgeV1*
kirin_hypha_product_signal_v1() noexcept
{
    return &hypha::signal_product::api;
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
