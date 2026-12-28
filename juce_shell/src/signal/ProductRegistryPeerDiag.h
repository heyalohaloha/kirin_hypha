// Included inside the registry. Local diagnostic of a required witness that is leaving.
    void noteLeaving (const ProductPair& pair, Word token) const noexcept
    {
        const auto it = members.find (token);
        if (it != members.end()) pair.notePeer (peer_diag::Path::detach, it->second.identity);
    }
