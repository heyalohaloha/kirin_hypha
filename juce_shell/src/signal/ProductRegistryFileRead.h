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
SignalFile takeSignalFile (Word serial) noexcept
{
    SignalFile output;
    locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (serial);
        if (it != r.members.end() && it->second.identity.post) output = std::move (it->second.readSignal);
        return 1;
    });
    return output;
}
bool readCurrentPostItem (const EndpointLease& lease, CurrentPostItem& out) noexcept
{
    return locked ([&] (auto& r) -> Word {
        if (lease.slot >= r.slots.size()) return 0;
        const auto post = r.members.find (lease.serial);
        if (post == r.members.end() || ! post->second.identity.post
            || post->second.assignment != lease.run) return 0;
        auto* pair = r.slots[lease.slot].control();
        return pair && pair->readCurrentPostItem (lease, out);
    }) != 0;
}
