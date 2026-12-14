#include "PluginProcessor.h"
#include "HyphaObservatoryResizeContract.h"
#include "HyphaObservatoryContract.h"
#include "kirin_hypha_watch_metadata.h"

void KirinHyphaProcessorBase::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock pairLock (automaticPair.lock);
    // Hosts may restore PRE and POST in either order; exact ID becomes a Waiting fixed-path latch.
    juce::String livePairProjectHash, livePairInstanceId;
    if (pairedPreLocator (livePairProjectHash, livePairInstanceId))
    {
        persistPairInstanceId = livePairInstanceId;
        persistPairProjectHash = livePairProjectHash;
    }
    else if (writesEnabled.load (std::memory_order_acquire))
    {
        persistPairInstanceId.clear();
        persistPairProjectHash.clear();
    }
    juce::XmlElement xml ("KirinHyphaState");
    xml.setAttribute ("instance_id",      persistInstanceId);
    xml.setAttribute ("project_uuid",     persistProjectUuid);
    xml.setAttribute ("daw_session_uuid", persistDawSessionUuid);
    xml.setAttribute ("name",             persistName);
    xml.setAttribute ("pair_pre_name",    persistPairName);
    xml.setAttribute ("pair_explicitly_disconnected", automaticPair.disconnected.load());
    xml.setAttribute ("paired_pre_instance_id", persistPairInstanceId);
    xml.setAttribute ("paired_pre_project_hash", persistPairProjectHash);
    xml.setAttribute ("loudness_view",
                      persistShortTermLoudness.load (std::memory_order_acquire) ? "S" : "M");
    spectrumAverage.write (xml);
    if (role == Role::Post)
    {
        const auto selection = spectrumDisplaySelection();
        const auto single = spectrumSingleChannelMode();
        if (selection != KIRIN_SPECTRUM_CHANNEL_LR)
            xml.setAttribute ("freq_display_selection", static_cast<int> (selection));
        if (single != KIRIN_SPECTRUM_CHANNEL_LR)
            xml.setAttribute ("freq_single_channel", static_cast<int> (single));
    }
    displaySettings.write (xml);
    xml.setAttribute ("display_state_version", 5);
    xml.setAttribute ("observatory_domain", (int) observatoryDomainPreference());
    if (role == Role::Post) xml.setAttribute ("measure_view_mode", (int) measureModePreference());
    xml.setAttribute ("observatory_target", (int) observatoryTargetPreference());
    xml.setAttribute ("observatory_time_range", (int) observatoryTimeRangePreference());
    xml.setAttribute ("observatory_size", (int) spectrumSizePreference());
    const auto editorSize = hypha::observatory::unpackEditorSize (
        observatoryEditorSizePreference());
    xml.setAttribute ("observatory_width", editorSize.width);
    xml.setAttribute ("observatory_height", editorSize.height);
    xml.setAttribute ("meter_context", (int) hypha::meter_context::stateValue (
        meterContextPreference()));
    xml.setAttribute ("scale_mode", (int) hypha::meter_context::stateValue (
        scaleModePreference()));
    xml.setAttribute ("hybrid_vu_on_record", hybridVuOnRecordPreference());
    xml.setAttribute ("vu_face_metric", static_cast<int> (metricFacePreference()));
    if (luChoicePreference() != 0) xml.setAttribute ("vu_lu_choice", (int) luChoicePreference()); // VU face, M by default
    if (! liveCompareAutoAlign()) xml.setAttribute ("live_auto_align", false); // on by default, never written
    if (wholeMatchPreferred()) xml.setAttribute ("live_match_all_played", true);
    if (liveCompare.listenPre.load (std::memory_order_acquire)) xml.setAttribute ("live_listen_pre", true); // POST by default
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    {
        std::shared_ptr<hypha::reference_audition::ReferenceComparisonController> controller;
        { const juce::ScopedLock lock (handleLock); controller = referenceAuditionController; }
        if (controller) controller->savedSettings().write (xml);
    }
   #endif
    copyXmlToBinary (xml, destData);
}
void KirinHyphaProcessorBase::setStateInformation (const void* data, int sizeInBytes)
{
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.invalidate();
   #endif
    signalMeasureCallback.invalidateForNativeRelease();
    stateInformationSeen.store (true, std::memory_order_release);
    // Revoke the old output before waiting for any non-RT pair operation.
    const auto restore = liveCompare.authority.restoringState();
    // Even a preset restoring the same visible page creates a new observation boundary.
    { const juce::ScopedLock lock (handleLock);
      if (hyphaHandle != nullptr) kirin_hypha_watch_retire_format_observations (hyphaHandle); }
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (hypha::live_compare::afterLiveBlindRestoreFenceForTest) hypha::live_compare::afterLiveBlindRestoreFenceForTest();
   #endif
    const juce::ScopedLock pairLock (automaticPair.lock);
    requestServiceTimer();
    // B-069/B-072: restore the 4 identity keys + pair target into the persist members. May
    // run before or after prepareToPlay (JUCE does not guarantee ordering); the FFI receives
    // these at enable time (enableWritesNow), deferred to the message-thread Timer.

    juce::String restoredInstanceId, restoredProjectUuid, restoredDawSessionUuid;
    juce::String restoredName, restoredPairName, restoredPairInstanceId, restoredPairProjectHash;
    hypha::display_settings::Values restoredDisplaySettings;
    auto restoredSpectrumAverage = hypha::spectrum_average::Choice::live;
    uint8_t restoredFreqDisplay = KIRIN_SPECTRUM_CHANNEL_LR;
    uint8_t restoredFreqSingle = KIRIN_SPECTRUM_CHANNEL_LR;
    bool restoredShortTermLoudness = false;
    uint8_t restoredObservatoryDomain = 0, restoredMeasureMode = 0;
    uint8_t restoredObservatoryTarget = 0;
    uint8_t restoredObservatoryTimeRange = 0, restoredLuChoice = 0, restoredMetricFace = 255;
    // A state with no size (older JUCE, nih-plug) opens at the default 200%, as a new one does.
    uint8_t restoredObservatorySize = hypha::observatory::defaultSizePresetIndex;
    int restoredEditorWidth = hypha::observatory::defaultEditorSize().width;
    int restoredEditorHeight = hypha::observatory::defaultEditorSize().height;
    auto restoredMeterContext = hypha::meter_context::defaultContext;
    auto restoredScaleMode = hypha::meter_context::defaultScale;
    bool restoredHybridVuOnRecord = true, restoredAutoAlign = true, restoredListenPre = false, restored = false;
    bool restoredWholeMatch = false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::reference_audition::ReferenceComparisonSettings restoredReference;
   #endif

    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName ("KirinHyphaState"))
        {
           #if ! KIRIN_HYPHA_PRE_DISPLAY
            restoredReference = hypha::reference_audition::ReferenceComparisonSettings::read (*xml);
           #endif
            restoredDisplaySettings = hypha::display_settings::Preference::read (*xml);
            restoredSpectrumAverage = hypha::spectrum_average::Preference::read (*xml);
            const auto freqValue = [&] (const auto* field, uint8_t max)
            {
                const auto value = xml->getStringAttribute (field);
                if (value.length() != 1 || ! value.containsOnly ("0123"))
                    return uint8_t { KIRIN_SPECTRUM_CHANNEL_LR };
                const auto decoded = static_cast<uint8_t> (value.getIntValue());
                return decoded <= max ? decoded : uint8_t { KIRIN_SPECTRUM_CHANNEL_LR };
            };
            restoredFreqDisplay = freqValue ("freq_display_selection", KIRIN_SPECTRUM_SELECTION_MID_SIDE);
            restoredFreqSingle = freqValue ("freq_single_channel", KIRIN_SPECTRUM_CHANNEL_SIDE);
            automaticPair.disconnected.store (xml->getBoolAttribute ("pair_explicitly_disconnected", false));
            restoredInstanceId     = xml->getStringAttribute ("instance_id");
            restoredProjectUuid    = xml->getStringAttribute ("project_uuid");
            restoredDawSessionUuid = xml->getStringAttribute ("daw_session_uuid");
            restoredName           = xml->getStringAttribute ("name");
            restoredPairName       = xml->getStringAttribute ("pair_pre_name");
            restoredPairInstanceId = xml->getStringAttribute ("paired_pre_instance_id");
            restoredPairProjectHash = xml->getStringAttribute ("paired_pre_project_hash");
            restoredShortTermLoudness = xml->getStringAttribute ("loudness_view") == "S";
            if (role == Role::Post)
            {
                const auto mode = xml->getIntAttribute ("measure_view_mode", 0);
                if (mode >= 0 && mode <= 2) restoredMeasureMode = static_cast<uint8_t> (mode);
            }
            const int displayStateVersion = xml->getIntAttribute ("display_state_version", 0);
            if (displayStateVersion >= 2)
            {
                namespace obs = hypha::observatory;
                const auto savedDomain = xml->getIntAttribute ("observatory_domain", 0);
                if (savedDomain >= 0 && savedDomain <= obs::stateValue (obs::Domain::measure))
                    restoredObservatoryDomain = obs::stateValue (obs::domainFromState (
                        role == Role::Post ? obs::Role::post : obs::Role::pre, static_cast<uint8_t> (savedDomain)));
                restoredObservatoryTarget = (uint8_t) juce::jlimit (
                    0, 1, xml->getIntAttribute ("observatory_target", 0));
                restoredObservatoryTimeRange = (uint8_t) juce::jlimit (
                    0, 4, xml->getIntAttribute ("observatory_time_range", 0));
                restoredObservatorySize = (uint8_t) juce::jlimit (
                    0, 4, xml->getIntAttribute ("observatory_size", 0));
                const auto preset = hypha::observatory::sizePresets[restoredObservatorySize];
                const auto restoredEditorSize = hypha::observatory::editorSizeFromState (
                    displayStateVersion,
                    restoredObservatorySize,
                    xml->getIntAttribute ("observatory_width", preset.width),
                    xml->getIntAttribute ("observatory_height", preset.height));
                restoredEditorWidth = restoredEditorSize.width;
                restoredEditorHeight = restoredEditorSize.height;
            }
            if (displayStateVersion >= 4)
            {
                restoredMeterContext = hypha::meter_context::contextFromState (
                    (uint8_t) xml->getIntAttribute ("meter_context", 1));
                restoredScaleMode = hypha::meter_context::scaleFromState (
                    (uint8_t) xml->getIntAttribute ("scale_mode", 1));
            }
            if (displayStateVersion >= 5) restoredHybridVuOnRecord =
                xml->getBoolAttribute ("hybrid_vu_on_record", true);
            restoredAutoAlign = xml->getBoolAttribute ("live_auto_align", true);
            restoredWholeMatch = xml->getBoolAttribute ("live_match_all_played", false);
            restoredListenPre = xml->getBoolAttribute ("live_listen_pre", false);
            const auto savedLuChoice = (uint8_t) juce::jlimit (0, 5, xml->getIntAttribute ("vu_lu_choice", 0));
            restoredLuChoice = hypha::lu_needle::packChoice (hypha::lu_needle::packedLuFace (savedLuChoice),
                                                            hypha::lu_needle::packedWindow (savedLuChoice));
            if (xml->hasAttribute ("vu_face_metric"))
                restoredMetricFace = static_cast<uint8_t> (hypha::metric_needle::normaliseFace (xml->getIntAttribute ("vu_face_metric")));
            restored = true;
        }
    }

    // Existing Studio One projects contain the old nih-plug VST3 JSON state. The JUCE shell keeps
    // the same component CID and decodes that exact one-time legacy contract here, so switching the
    // shipped VST3 adapter does not fabricate new identities or lose the selected PRE name.
    if (! restored && data != nullptr && sizeInBytes > 0)
    {
        KirinLegacyNihState legacy {};
        if (kirin_hypha_decode_legacy_nih_state (
                static_cast<const uint8_t*> (data), (size_t) sizeInBytes, &legacy))
        {
            restoredInstanceId     = juce::String::fromUTF8 (legacy.instance_id);
            restoredProjectUuid    = juce::String::fromUTF8 (legacy.project_uuid);
            restoredDawSessionUuid = juce::String::fromUTF8 (legacy.daw_session_uuid);
            restoredName           = juce::String::fromUTF8 (legacy.name);
            restoredPairName       = juce::String::fromUTF8 (legacy.pair_pre_name);
            restored = true;
        }
    }

    if (restored)
    {
        spectrumAverage.set (restoredSpectrumAverage);
        if (role == Role::Post)
        {
            // Hosts may restore the chunk before negotiating stereo; the constructor's
            // provisional mono bus is not an incompatible project layout. Format prepare
            // normalises the selection once the actual layout is known.
            const bool knownNonStereo = getSampleRate() > 0.0 && getTotalNumInputChannels() != 2;
            const bool monoFallback = knownNonStereo && (restoredFreqDisplay == KIRIN_SPECTRUM_CHANNEL_SIDE
                        || restoredFreqDisplay == KIRIN_SPECTRUM_SELECTION_MID_SIDE);
            if (knownNonStereo && (monoFallback || restoredFreqSingle == KIRIN_SPECTRUM_CHANNEL_SIDE))
                restoredFreqSingle = KIRIN_SPECTRUM_CHANNEL_LR;
            if (monoFallback
                || (restoredFreqDisplay == KIRIN_SPECTRUM_SELECTION_MID_SIDE
                    && restoredObservatoryTarget != hypha::observatory::stateValue (
                        hypha::observatory::ObservationTarget::absolute)))
                restoredFreqDisplay = KIRIN_SPECTRUM_CHANNEL_LR;
            preferredSpectrumChannelMode.store (restoredFreqSingle, std::memory_order_release);
            preferredSpectrumDisplaySelection.store (restoredFreqDisplay, std::memory_order_release);
        }
        displaySettings.set (restoredDisplaySettings);
        liveCompare.autoAlign.store (restoredAutoAlign, std::memory_order_release);
        liveCompare.wholeMatchPreferred.store (restoredWholeMatch, std::memory_order_release);
        liveCompare.listenPre.store (restoredListenPre, std::memory_order_release); // remembered only; never starts LISTEN
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (role == Role::Post)
        {
            std::shared_ptr<hypha::reference_audition::ReferenceComparisonController> controller;
            {
                const juce::ScopedLock lock (handleLock);
                if (! referenceAuditionController) createReferenceAuditionController();
                controller = referenceAuditionController;
            }
            // Both state formats replace project facts and invalidate in-flight measurements.
            // Controller gate callbacks acquire handleLock: never enter with it held.
            controller->restoreSettings (restoredReference);
        }
       #endif
        if ((restoredInstanceId.isNotEmpty() && restoredInstanceId != persistInstanceId)
            || restoredPairName.isNotEmpty() || restoredPairInstanceId.isNotEmpty()
            || restoredPairProjectHash.isNotEmpty() || automaticPair.disconnected.load (std::memory_order_acquire))
            automaticPair.inhibited.store (true, std::memory_order_release);
        // Additive display state keeps established defaults for older JUCE and nih-plug states.
        persistShortTermLoudness.store (restoredShortTermLoudness, std::memory_order_release);
        preferredMeasureMode.store (restoredMeasureMode, std::memory_order_release);
        preferredObservatoryDomain.store (restoredObservatoryDomain, std::memory_order_release);
        preferredObservatoryTarget.store (restoredObservatoryTarget, std::memory_order_release);
        preferredObservatoryTimeRange.store (restoredObservatoryTimeRange,
                                              std::memory_order_release);
        preferredSpectrumSize.store (restoredObservatorySize, std::memory_order_release);
        preferredEditorSize.store (hypha::observatory::packEditorSize (
            { restoredEditorWidth, restoredEditorHeight }), std::memory_order_release);
        // Restore shares DRUM admission, without writing a host change notification back.
        setMeterContextPreference (restoredMeterContext, false);
        preferredScaleMode.store (
            hypha::meter_context::stateValue (restoredScaleMode), std::memory_order_release);
        preferredHybridVuOnRecord.store (restoredHybridVuOnRecord, std::memory_order_release);
        preferredLuChoice.store (restoredLuChoice, std::memory_order_release);
        preferredMetricFace.store (restoredMetricFace, std::memory_order_release);
        // This saved state has a TIME domain but no child-page field. Signal
        // the accepted restore, not a context switch or a pairing revocation.
        if (restoredObservatoryDomain == hypha::observatory::stateValue (hypha::observatory::Domain::time))
            restoredTimeSerial.fetch_add (1, std::memory_order_release);
        // Once writes are enabled, the io_thread has already snapshotted path identity. Only the
        // live-editable name/pair fields may be applied at that point; the exact-path writer stays
        // coherent with its established identity.
        if (writesEnabled.load (std::memory_order_acquire))
        {
            // Hosts may apply copied state after prepare/enable. Keep this processor's already
            // claimed identity and never import another processor's saved exact-pair authority.
            if (restoredInstanceId.isNotEmpty() && restoredInstanceId != persistInstanceId)
            {
                restoredPairName.clear();
                restoredPairInstanceId.clear();
                restoredPairProjectHash.clear();
            }
            persistName = restoredName;
            persistPairName = restoredPairName;
            persistPairInstanceId = restoredPairInstanceId;
            persistPairProjectHash = restoredPairProjectHash;
            const juce::ScopedLock sl (handleLock);
            if (hyphaHandle != nullptr)
            {
                if (role == Role::Post)
                    restorePersistedPairUnderHandleLock();
                else
                    kirin_hypha_set_pre_name (hyphaHandle, persistName.toRawUTF8());
            }
            return;
        }

        persistInstanceId = restoredInstanceId;
        persistProjectUuid = restoredProjectUuid;
        persistDawSessionUuid = restoredDawSessionUuid;
        persistName = restoredName;
        persistPairName = restoredPairName;
        persistPairInstanceId = restoredPairInstanceId;
        persistPairProjectHash = restoredPairProjectHash;
    }

    if (! writesEnabled.load (std::memory_order_acquire))
    {
        enableDelayTicks.store (0, std::memory_order_release);
        enablePending.store (true, std::memory_order_release);
    }
}
