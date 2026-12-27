// Included in the POST registry's anonymous namespace, message thread only.
void observeHost (Word token, Word when) noexcept
{
    locked ([&] (auto& r) -> Word {
        const auto it = r.members.find (token);
        if (it == r.members.end()) return 0;
        it->second.hostEvidenceAt = when;
        return 1;
    });
}
