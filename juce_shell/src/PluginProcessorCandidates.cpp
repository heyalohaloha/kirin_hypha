#include "PluginProcessor.h"
#include "kirin_hypha_identity_v2.h"
#include "HyphaPairCandidateBuffer.h"
#include "HyphaPairLabels.h"
#include "HyphaPairLocations.h"
#include <algorithm>
#include <map>

juce::Array<KirinHyphaProcessorBase::PreCandidate> KirinHyphaProcessorBase::enumeratePreCandidates (bool* complete) const
{
    juce::Array<PreCandidate> out;
    const juce::ScopedLock sl (handleLock);
    if (complete != nullptr) *complete = false;
    if (hyphaHandle == nullptr)
        return out;

    const auto buf = hypha::pair_candidates::readPairRows<KirinPreCandidateV2> (
        [this] (auto* rows, size_t cap) { return kirin_hypha_enumerate_pre_candidates_v2 (hyphaHandle, rows, cap); }, complete, hypha::pair_candidates::maximumCapacity);
    for (size_t i = 0; i < buf.size(); ++i)
    {
        PreCandidate c;
        c.instanceId = juce::String::fromUTF8 (buf[i].instance_id);
        c.name       = juce::String::fromUTF8 (buf[i].name);
        c.hasName    = (buf[i].has_name != 0);
        out.add (c);
    }
    return out;
}

// The other hosts' track names: the ones each PRE already publishes for its own instance.
void KirinHyphaProcessorBase::applyPublishedTrackNames (juce::Array<PreCandidate>& candidates) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr || candidates.isEmpty())
        return;
    const auto rows = hypha::pair_candidates::readPairRows<KirinPreTrackName> (
        [this] (auto* out, size_t cap) { return kirin_hypha_enumerate_pre_track_names (hyphaHandle, out, cap); });
    std::map<juce::String, juce::String> names;
    for (const auto& row : rows)
        names.emplace (juce::String::fromUTF8 (row.instance_id), juce::String::fromUTF8 (row.track_name));
    for (auto& candidate : candidates)
        if (const auto found = names.find (candidate.instanceId); found != names.end())
            candidate.hostName = found->second;
}

juce::Array<KirinHyphaProcessorBase::PreCandidate> KirinHyphaProcessorBase::enumeratePreCandidatesForMenu (bool* complete) const
{
    auto result = enumeratePreCandidates (complete); // release the FFI lock before host state callbacks
    applyPublishedTrackNames (result);
    arrangePreCandidatesForMenu (result);
    return result;
}

void KirinHyphaProcessorBase::arrangePreCandidatesForMenu (juce::Array<PreCandidate>& result) const
{
    // REAPER's own live answer, where there is one, replaces the name the PRE published.
    hypha::pair_labels::describeLocations (result, nativeHostContext.reaper.candidateNames());
    // Presentation only. Exact instance IDs still own the same immutable menu rows.
    std::stable_sort (result.begin(), result.end(), [] (const PreCandidate& a, const PreCandidate& b) {
        const bool aKnown = a.hostName.isNotEmpty(), bKnown = b.hostName.isNotEmpty();
        if (aKnown != bKnown) return aKnown;
        const auto track = a.hostName.compareIgnoreCase (b.hostName);
        if (track != 0) return track < 0;
        if (a.chainPosition != b.chainPosition)
        {
            if (a.chainPosition < 0) return false;
            if (b.chainPosition < 0) return true;
            return a.chainPosition < b.chainPosition;
        }
        const auto name = a.name.compareIgnoreCase (b.name);
        return name != 0 ? name < 0 : a.instanceId.compare (b.instanceId) < 0;
    });
}

juce::Array<KirinHyphaProcessorBase::PostPairClaim> KirinHyphaProcessorBase::enumeratePostPairClaims (bool* complete) const
{
    juce::Array<PostPairClaim> out;
    const juce::ScopedLock sl (handleLock);
    if (complete != nullptr) *complete = false;
    if (hyphaHandle == nullptr)
        return out;

    const auto buf = hypha::pair_candidates::readPairRows<KirinPostPairClaimV2> (
        [this] (auto* rows, size_t cap) { return kirin_hypha_enumerate_post_pair_claims_v2 (hyphaHandle, rows, cap); }, complete, hypha::pair_candidates::maximumCapacity);
    for (size_t i = 0; i < buf.size(); ++i)
    {
        PostPairClaim c;
        c.instanceId      = juce::String::fromUTF8 (buf[i].instance_id);
        c.pairPreName     = juce::String::fromUTF8 (buf[i].pair_pre_name);
        c.hasPairPreName  = (buf[i].has_pair_pre_name != 0);
        c.pairedPreInstanceId = juce::String::fromUTF8 (buf[i].paired_pre_instance_id);
        c.hasPairedPreInstanceId = (buf[i].has_paired_pre_instance_id != 0);
        out.add (c);
    }
    return out;
}


hypha::pair_preview::Ticket KirinHyphaProcessorBase::createPairPreview() const
{
    const juce::ScopedLock lock (handleLock);
    return hypha::pair_preview::Ticket (kirin_hypha_pair_preview_create (hyphaHandle));
}

bool KirinHyphaProcessorBase::pairPreviewMatches (const KirinPairPreview* preview) const
{
    const juce::ScopedLock lock (handleLock);
    return kirin_hypha_pair_preview_matches (hyphaHandle, preview);
}

bool KirinHyphaProcessorBase::automaticPairNeedsService() const
{
    const juce::ScopedLock pairLock (automaticPair.lock);
    return role == Role::Post && writesEnabled.load (std::memory_order_acquire)
        && ! automaticPair.inhibited.load (std::memory_order_acquire)
        && ! automaticPair.disconnected.load (std::memory_order_acquire)
        // outputStates includes Record, LISTEN, BLIND and other output owners.
        && ! isHostRecording() && outputStates() == 0 && persistPairName.isEmpty() && persistPairInstanceId.isEmpty()
        && persistPairProjectHash.isEmpty() && pairStatus() == KIRIN_PAIR_STATUS_UNPAIRED;
}

KirinPairCandidateResult KirinHyphaProcessorBase::tryAutomaticPair (const KirinPairPreview* preview,
                                                 const KirinPairPreviewValue& observed,
                                                 bool* manualTrackChoice)
{
    if (manualTrackChoice) *manualTrackChoice = false;
    if (! automaticPairNeedsService()) return KIRIN_PAIR_CANDIDATE_REJECTED;
    // REAPER's host API is message-thread only; never call it under the pairing or FFI locks.
    const auto observedId = juce::String::fromUTF8 (observed.candidate.instance_id);
    const auto track = nativeHostContext.reaper.automaticPairTrackFor (observedId);
    bool defer;
    {
        const juce::ScopedLock pairLock (automaticPair.lock);
        defer = automaticPair.trackHistory.defer (observedId, track);
    }
    if (defer)
    {
        if (manualTrackChoice) *manualTrackChoice = true;
        return KIRIN_PAIR_CANDIDATE_REJECTED;
    }
    auto result = KIRIN_PAIR_CANDIDATE_REJECTED;
    {
        const juce::ScopedLock pairLock (automaticPair.lock);
        if (automaticPair.failedManualId.isNotEmpty()
            && automaticPair.failedManualId != juce::String::fromUTF8 (observed.candidate.instance_id))
            return KIRIN_PAIR_CANDIDATE_REJECTED;
        const auto eligible = [this] { return automaticPairNeedsService(); };
        KirinPairPreviewValue current {};
        if (! eligible() || ! preview || ! pairPreviewMatches (preview)
            || ! kirin_hypha_pair_preview_poll (preview, &current) || ! current.complete
            || ! current.has_single || current.generation != observed.generation
            || juce::String::fromUTF8 (current.candidate.instance_id)
                != juce::String::fromUTF8 (observed.candidate.instance_id)) return KIRIN_PAIR_CANDIDATE_REJECTED;
        struct CommitBudget
        {
            bool owned = kirin_hypha_auto_pair_commit_begin();
            ~CommitBudget() { if (owned) kirin_hypha_auto_pair_commit_end(); }
        } budget;
        if (! budget.owned) return KIRIN_PAIR_CANDIDATE_REJECTED;
        // Re-read the menu's candidate and claim lists immediately before exact selection.
        bool preComplete = false, claimsComplete = false;
        const auto candidates = enumeratePreCandidates (&preComplete);
        if (! kirin_hypha_auto_pair_commit_allowed() || ! preComplete) return KIRIN_PAIR_CANDIDATE_REJECTED;
        const auto claims = enumeratePostPairClaims (&claimsComplete);
        if (! kirin_hypha_auto_pair_commit_allowed() || ! claimsComplete) return KIRIN_PAIR_CANDIDATE_REJECTED;
        const auto ownId = instanceId();
        const auto id = juce::String::fromUTF8 (current.candidate.instance_id);
        int available = 0;
        bool sameCandidate = false;
        const hypha::pair_labels::ClaimIndex claimIndex (ownId, claims);
        for (const auto& candidate : candidates)
            if (! claimIndex.claimed (candidate)) { ++available; sameCandidate = candidate.instanceId == id; }
        KirinPairPreviewValue confirmed {};
        if (available != 1 || ! sameCandidate || ! pairPreviewMatches (preview)
            || ! kirin_hypha_pair_preview_poll (preview, &confirmed) || ! confirmed.complete
            || ! confirmed.has_single || confirmed.generation != current.generation
            || juce::String::fromUTF8 (confirmed.candidate.instance_id) != id || ! eligible()) return KIRIN_PAIR_CANDIDATE_REJECTED;
        if (! kirin_hypha_auto_pair_commit_allowed()) return KIRIN_PAIR_CANDIDATE_REJECTED;
        result = applyPairCandidate (id, juce::String::fromUTF8 (current.candidate.name), true);
        if (result == KIRIN_PAIR_CANDIDATE_SELECTED) automaticPair.inhibited.store (true, std::memory_order_release);
    }
    if (result == KIRIN_PAIR_CANDIDATE_SELECTED) updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
    return result;
}

void KirinHyphaProcessorBase::clearPairCandidate()
{
    automaticPair.inhibited.store (true, std::memory_order_release);
    {
        const juce::ScopedLock pairLock (automaticPair.lock);
        automaticPair.failedManualId.clear();
        automaticPair.disconnected.store (true, std::memory_order_release);
        invalidateLiveComparePair();
        // No start on the pair just let go. With nothing prepared here, the pairs beside it are left alone.
        if (signalMeasureCallback.hasPrepared()) signalMeasureCallback.invalidateForNativeRelease (SignalEnd::pairChanged);
        {
            const juce::ScopedLock lock (handleLock);
            if (hyphaHandle != nullptr)
                kirin_hypha_set_pair_target (hyphaHandle, "");
        }
        persistPairName.clear();
        persistPairProjectHash.clear();
        persistPairInstanceId.clear();
    }
    updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}
