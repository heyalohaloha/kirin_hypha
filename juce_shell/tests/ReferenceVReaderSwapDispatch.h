// Included after v_direct_test fixtures.
inline void runVReaderSwapTest (const juce::File& root, const juce::String& mode)
{
    using namespace v_direct_test;
    if (mode == "--v-direct-claims") vDirectSwapClaimsOneBankPerPost (root);
    else if (mode == "--v-direct-seek") vDirectSwapWaitsAtLatestSeek (root);
    else if (mode == "--v-direct-choice") vDirectSwapOrdersCommitAgainstUserChoice (root);
    else if (mode == "--v-direct-late") vDirectSwapRejectsD2AfterD1Returns (root);
    else if (mode == "--v-direct-retire") vDirectSwapRetiresOnlyTheOwnedGeneration (root);
    else if (mode == "--v-direct-expiry") { vDirectSwapExpiresOnceToA (root); vDirectPausedBlind (root.getChildFile ("paused")); }
    else if (mode == "--v-direct-press")
    {
        vDirectPressAfterRemount (root); vDirectOutsidePress (root.getChildFile ("outside"));
        vBlindProvisionalStartMustNotLeakVersionAfterGap (root.getChildFile ("commit-gap"));
        vBlindPressDuringGapReservationRead (root.getChildFile ("press-during-gap-read"));
        vBlindPressBeforeCallbackLapse (root.getChildFile ("lapse"));
        vBlindWaitEndsWithRefusal (root.getChildFile ("refused-wait"));
        vBlindAudioResumesBeforeLapseService (root.getChildFile ("audio-first"));
        vBlindAudioResumesBeforeLapseService (root.getChildFile ("service-inside"), true);
        vBlindCloseOnResume (root.getChildFile ("during-close"), BlindCloseOrder::duringCancel);
        vBlindCloseOnResume (root.getChildFile ("after-block"), BlindCloseOrder::afterBlock);
        vBlindCloseOnResume (root.getChildFile ("close-first"), BlindCloseOrder::beforeLapse);
    }
    else if (mode == "--v-direct-blind-expiry-race") vDirectBlindPastEndKeepsTrial (root, true);
    else if (mode == "--v-direct-blind-manifest-omission") vDirectBlindManifestOmission (root);
    else if (mode == "--v-direct-blind-reattach-same")
    {
        vDirectBlindManifestOmission (root, BlindReattachCase::sameVersion);
        vDirectEndWhileWaiting (root.getChildFile ("end-while-waiting"));
    }
    else if (mode == "--v-direct-blind-callback-gap-past-end") vDirectBlindManifestOmission (root, BlindReattachCase::callbackGapPastEnd);
    else if (mode == "--v-direct-blind-reattach-other") vDirectBlindManifestOmission (root, BlindReattachCase::differentVersion);
    else if (mode == "--v-direct-blind-reattach-expired") vDirectBlindManifestOmission (root, BlindReattachCase::expired);
    else if (mode == "--v-direct-blind-reattach-retained") vDirectBlindManifestOmission (root, BlindReattachCase::retainedPublication);
    else if (mode == "--v-direct-blind-reattach-read-retry") vDirectBlindManifestOmission (root, BlindReattachCase::readRetry);
    else if (mode == "--v-direct-blind-reattach-closed") vDirectBlindManifestOmission (root, BlindReattachCase::closedEditor);
    else if (mode == "--v-direct-blind-past-end")
    {
        vDirectBlindPastEndKeepsTrial (root);
        vBlindSongEndInsideBlock (root.getChildFile ("inside-block"), 100);
        vBlindSongEndInsideBlock (root.getChildFile ("block-edge"), 256);
    }
    else if (mode == "--v-direct-slow-normal-read") vDirectSlowNormalRead (root);
    else if (mode == "--v-direct-old-shutdown") vDirectOldRefillCancelsOnShutdown (root);
    else if (mode == "--v-direct-shutdown") vDirectShutdownDuringRead (root);
    else if (mode == "--v-direct-path-callback") vDirectSwapPublishesAfterPathCheckAdvancesCallback (root);
    else if (mode == "--v-direct-retired-refill") vDirectOldRefillCancelsOnShutdown (root, true);
    else if (mode == "--v-direct-blind-publication") vDirectBlindDuringPublication (root);
    else if (mode == "--v-direct-resume-past-end") vResumeAfterReattachPlaysD2 (root, true);
    else if (mode == "--v-direct-reattach-blocked-reader") vReattachCancelsBlockedReader (root);
    else if (mode == "--v-direct-reattach-normal-resume") vNormalManifestReattach (root, false);
    else if (mode == "--v-direct-reattach-normal-late") vNormalManifestReattach (root, true);
    else if (mode == "--v-direct-reattach-normal-repeat") vNormalManifestReattach (root, false, true);
    else if (mode == "--v-direct-reattach-first-expired") vNormalManifestReattach (root, false, false, false, false, 1);
    else if (mode == "--v-direct-reattach-first-closed") vNormalManifestReattach (root, false, false, false, false, 2);
    else if (mode == "--v-direct-reattach-next-publication") vNormalManifestReattach (root, false, false, false, false, 0, true);
    else if (mode == "--v-direct-reattach-new-path") vNormalManifestReattach (root, false, false, false, false, 0, false, 1);
    else if (mode == "--v-direct-reattach-copy-blocked") vPrivateReattachDoesNotOwnBlockedIo (root);
    else if (mode == "--v-direct-reattach-failure-lifetime") vPrivateReattachFailureHasLifetime (root);
    else if (mode == "--v-direct-reattach-stale-proof") vPrivateReattachRejectsStaleCopy (root);
    else if (mode == "--v-direct-reattach-reuse-copy") vNormalManifestReattach (root, false, false, false, false, 0, false, 4);
    else if (mode == "--v-direct-reattach-copy-required") vNormalManifestReattach (root, false, false, false, true);
    else if (mode == "--v-direct-reattach-normal-retained") vNormalManifestReattach (root, false, false, true);
    else if (mode == "--v-direct-blind-reattach-end") vDirectBlindManifestOmission (root, BlindReattachCase::explicitEnd);
    else if (mode == "--v-direct-resume-expiry-outside") vResumeAfterReattachPlaysD2 (root, false, true);
    else if (mode == "--v-direct-resume-worker-unavailable") vResumeAfterReattachPlaysD2 (root, false, true, true);
    else if (mode == "--v-direct-resume-realign-later-copy") testReferenceVersionPosition (root, true);
    else if (mode == "--v-direct-resume") vResumeAfterReattachPlaysD2 (root);
    else if (mode == "--v-direct-pcm") testVDirectRemountDuringPlayback (root);
    else require (false, "unknown direct Version test");
}
