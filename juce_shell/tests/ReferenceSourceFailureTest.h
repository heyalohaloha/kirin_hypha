#pragma once
#include "../src/AtomicFile.h"
namespace
{
void verifySourceFailureReasons (const juce::File& root, ref::RuntimeCandidate candidate)
{
    const auto file = root.getChildFile ("undecodable-fixture.wav");
    require (hypha::storage::writeText (file, "fixture bytes that are not encoded audio"), "write disposable undecodable source");
    const auto hash = juce::SHA256 (file).toHexString();
    const auto pcm = juce::String::repeatedString ("f", 64);
    candidate.sourceIdentityKey = "catalog:source-test:" + hash + ":" + pcm;
    candidate.sourceArtifact = stageRuntimeV2Artifact (root, "sources", makeRuntimeV2Source (file, hash, pcm));
    ref::RuntimeV2SourceRepository repository (root);
    const auto source = repository.load (candidate);
    require (source.accepted(), "source descriptor and hash are valid before decoder failure");
    require (repository.verifySourceFile (*source.source) == "reference_source_decode_failed",
             "a valid hash with undecodable audio reports open/decode failure rather than changed source");
    require (file.deleteFile(), "remove only fixture audio");
    require (repository.verifySourceFile (*source.source) == "reference_source_read_failed",
             "a removed source reports the unavailable file separately");
    // Only macOS's refusal takes the new name; a missing file, file permissions and a good open do not.
    const juce::String unread ("reference_source_read_failed");
   #if JUCE_MAC
    require (ref::readFailureName (EPERM) == ref::sourceReadBlocked, "a file macOS refuses the DAW is named as such");
   #else
    require (ref::readFailureName (EPERM) == unread, "only macOS has this refusal");
   #endif
    for (const int other : { 0, ENOENT, EACCES, EIO })
        require (ref::readFailureName (other) == unread, "another failed open stays a read failure");
    require (ref::unreadSource (unread) && ref::unreadSource (ref::sourceReadBlocked)
                 && ! ref::unreadSource ({}) && ! ref::unreadSource ("reference_source_changed"),
             "an unread file is looked at again, an answer about its bytes is kept");
    require (ref::revision_detail::OpenFile (file).failureName() == unread, "the real open of a removed file is not a refusal");
   #if ! JUCE_WINDOWS
    require (hypha::storage::writeText (file, "x") && ::chmod (file.getFullPathName().toRawUTF8(), 0) == 0, "a file without permissions");
    ref::RuntimeFileRevision opened; // the read really failed: a good open also has no name of its own
    const ref::revision_detail::OpenFile denied (file); // both answers come from the same open
    require (::geteuid() == 0 || (! denied.revision (opened) && denied.failureName() == unread),
             "ordinary file permissions are not macOS's refusal");
    require (file.deleteFile(), "remove only fixture audio");
   #endif
}
}
