// Included at file scope by PluginProcessorPairing.cpp.
// The selected source is not present in the current live choices, NOT proof
// that a plugin died. The user may explicitly select a unique replacement.
// Ordinary Watch only: never disturb Record, LISTEN, APP or an output owner.
std::optional<KirinHyphaProcessorBase::MissingPairRepair> KirinHyphaProcessorBase::missingPairRepairOffer() const
{
    const juce::ScopedLock pairLock (automaticPair.lock);
    if (role != Role::Post || ! writesEnabled.load (std::memory_order_acquire)
        || liveCompare.authority.restoring() || restoredPairNeedsChoice()
        || isHostRecording() || isRecording() || outputStates() != 0) return {};
    const auto ticket = restoreOrPairTicket();
    const auto old = pairedPreInstanceId();
    if (old.isEmpty() || pairStatus() != KIRIN_PAIR_STATUS_PAIRED) return {};
    const auto candidates = enumeratePreCandidates();
    const auto claims = enumeratePostPairClaims();
    const auto own = instanceId();
    const auto index = hypha::pair_repair::uniqueMissingRepairIndex (candidates, old,
        static_cast<std::size_t> (claims.size()), [&] (const auto& c)
        {
            if (c.instanceId.isEmpty()) return false;
            for (const auto& claim:claims)
                if (claim.instanceId != own && ((claim.hasPairedPreInstanceId && claim.pairedPreInstanceId == c.instanceId)
                    || (!claim.hasPairedPreInstanceId && claim.hasPairPreName && c.hasName
                        && c.name.isNotEmpty() && claim.pairPreName == c.name))) return false;
            return true;
        });
    if (! index || ticket != restoreOrPairTicket()) return {};
    const auto& c = candidates.getReference (static_cast<int> (*index));
    return MissingPairRepair{old,c.instanceId,c.hasName ? c.name : juce::String{},ticket};
}

bool KirinHyphaProcessorBase::repairMissingPair (const MissingPairRepair& expected)
{
    bool selected = false;
    {
        const juce::ScopedLock pairLock (automaticPair.lock);
        const auto current = missingPairRepairOffer();
        if (! current || ! (*current == expected) || outputStates() != 0 || isHostRecording() || isRecording())
            return false;
        // Existing guarded exact transaction checks live scope and claim
        // again before invalidating old output. No name matching or auto pair.
        selected = applyPairCandidate (current->newId, current->name, false) == KIRIN_PAIR_CANDIDATE_SELECTED;
        if (selected)
        {
            automaticPair.failedManualId.clear();
            automaticPair.inhibited.store (true, std::memory_order_release);
            automaticPair.disconnected.store (false, std::memory_order_release);
        }
    }
    if (selected) updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
    return selected;
}
