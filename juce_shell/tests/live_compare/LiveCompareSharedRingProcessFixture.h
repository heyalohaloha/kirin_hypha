// Internal implementation fragment; included at its original scope.
// PRE creates the ring for its identity; POST opens it for the same key and rate only.
static void sharedRingPairsOnlyTheSameIdentityAndRate()
{
    const auto name = sharedRingName (pairKeyForPreInstance ("pre-instance-id"));
    require (name.size() <= 31 && name.rfind ("/kh-lc20-", 0) == 0, "versioned name fits the POSIX limit");
    require (pairKeyForPreInstance ("a") != pairKeyForPreInstance ("b"), "different PRE identities give different keys");
    const auto saved = "live-compare-session-test";
    const auto process = w5ProcessId();
    const auto other = process == 1 ? 2u : 1u;
    const auto pairKey = runtimePairKey (saved, process);
    const auto separate = runtimePairKey (saved, other);
    require (runtimePairKey (saved, 0) == 0 && pairKey != separate
             && sharedRingName (pairKey) != sharedRingName (separate),
             "different simulated DAW processes reserve independent runtime names");
    SharedRingMapping concurrent;
    require (concurrent.create (separate, 48000), "other process identity reservation fixture");
    require (sharedRingAvailable(), "macOS and Windows map the ring");
    SharedRingMapping pre, post, wrongRate;
    require (pre.create (pairKey, 48000), "PRE creates its ring");
    hypha::tests::verifySharedRingAbi (pre, wrongRate, pairKey, require);
    require (post.open (pairKey, 48000), "POST opens the ring of its PRE");
    require (! wrongRate.open (pairKey, 44100), "a ring for another rate is refused");
    require (pre.ring()->header.demand.load() == 1, "both roles see the same memory");
    post.close();
    require (pre.ring()->header.demand.load() == 0, "closing POST clears its demand");
    require (post.open (pairKey, 48000) && post.ring()->header.ownerClosed.load() == 0,
             "an open PRE ring is live");
    pre.close();
    require (post.ring()->header.ownerClosed.load() == 1, "POST learns that PRE closed its ring");
    SharedRingMapping late;
    require (! late.open (pairKey, 48000), "a ring its PRE closed is never opened again");
    // PRE prepares again while POST still holds the closed ring (on Windows the section keeps its
    // name): PRE gets a new ring, the old one stays closed for that POST, and a new POST opens the
    // new one.
    SharedRingMapping again, newer;
    require (again.create (pairKey, 48000), "PRE creates a new ring while POST holds the old one");
    post.close();
    require (again.ring()->header.demand.load() == 0,
             "the old ring stays closed and apart from the new one");
    require (newer.open (pairKey, 48000) && newer.ring()->header.demand.load() == 1
                 && newer.ring()->header.ownerClosed.load() == 0,
             "a new POST opens the new ring");
    post.close();
    newer.close();
    again.close();
    require (! late.open (pairKey, 48000), "nothing is left open after every owner closed");
    // INV-LC9: a PRE that is one channel of a multi-mono set stamps its ring, and POST reads it.
    SharedRingMapping channel, reader;
    require (channel.create (pairKey, 48000, ringSourceMultiMono), "a multi-mono PRE creates its ring");
    require (reader.open (pairKey, 48000) && reader.ring()->header.source.load() == ringSourceMultiMono,
             "POST sees that PRE is one channel of a multi-mono set");
    reader.close();
    channel.close();
    require (again.create (pairKey, 48000) && again.ring()->header.source.load() == 0,
             "a stereo or mono-track PRE stamps none");
    again.close();
}
