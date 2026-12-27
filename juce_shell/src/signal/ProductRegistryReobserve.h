// Included inside the registry's anonymous namespace, message thread only.
// A Hypha a run is watching only changed how large its callbacks are. Leaving and coming
// back would end that run ("the PRE and POST pair changed") although nobody missed a block:
// the witness cell and its serial stay, only the identity is read again. A block that was
// really missed still ends the run, through that same cell.
std::uint32_t reobserve (Word token, const EndpointIdentity* id) noexcept
{
    if (! id) return 0;
    return static_cast<std::uint32_t> (locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (token);
        if (it == r.members.end() || ! (observed (id->host) || monitorOnly (*id))
            || ! onlyCallbackSizeChanged (it->second.identity, *id)) return 0;
        // The measuring endpoint itself always starts over, as before.
        for (auto& s : r.slots)
            if (auto* p = s.control(); p && p->owns (token) && r.owner.holds (p->prepared.pair.run)) return 0;
        // Its own waiting offer was made for the old size: that ends, as it did.
        for (auto& s : r.slots)
            if (auto* p = s.control(); p && p->owns (token)) p->detach (token);
        r.clearProofsFor (it->second.identity.project);
        // Read back as a newly registered one, except for what still ties it to that offer.
        const auto assignment = it->second.assignment;
        const auto cell = it->second.witness;
        it->second = Participant { *id, assignment, 0, 0, cell };
        r.retireOrphanedStages();
        r.collectRetired();
        return 1;
    }));
}
