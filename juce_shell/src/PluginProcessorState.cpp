#include "PluginProcessor.h"
#include "HyphaObservatoryResizeContract.h"
#include "HyphaObservatoryContract.h"
#include "HyphaRestoreDisconnectFlag.h"
#include "HyphaRestoreInteger.h"
#include "HyphaRestoreDeviceBufferChoice.h"
#include "kirin_hypha_watch_metadata.h"

// POST TIME's child page (HISTORY / ATTACK / SHARP / LIVE) is display only: saved when the user changes it,
// restored as the page shown, never as a running engine or output right.
void KirinHyphaProcessorBase::setTimePagePreference (hypha::analysis_navigation::Page page)
{
    namespace nav = hypha::analysis_navigation;
    if (role != Role::Post) return;
    page = nav::readSavedTimePage (nav::savedTimePage (page));
    if (preferredTimePage.exchange (page, std::memory_order_acq_rel) != page)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

void KirinHyphaProcessorBase::getStateInformation (juce::MemoryBlock& destData)
{
    const juce::ScopedLock pairLock (automaticPair.lock);
    // Hosts may restore PRE and POST in either order; exact ID becomes a Waiting fixed-path latch.
    juce::String livePairProjectHash, livePairInstanceId;
    const auto disconnected = automaticPair.disconnected.load (std::memory_order_acquire);
    if (! disconnected && pairedPreLocator (livePairProjectHash, livePairInstanceId))
    {
        persistPairInstanceId = livePairInstanceId;
        persistPairProjectHash = livePairProjectHash;
    }
    // An enabled writer can temporarily lack a live locator while waiting
    // for the exact PRE. Only explicit disconnect clears the saved choice here.
    else if (disconnected)
    {
        persistPairName.clear();
        persistPairInstanceId.clear();
        persistPairProjectHash.clear();
    }
    juce::XmlElement xml ("KirinHyphaState");
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (wrapperType == wrapperType_VST3 && bypassParam != nullptr)
        xml.setAttribute ("vst3_bypass", vst3ParameterBypassed() ? 1 : 0);
   #endif
    xml.setAttribute ("instance_id",      persistInstanceId);
    xml.setAttribute ("project_uuid",     persistProjectUuid);
    xml.setAttribute ("daw_session_uuid", persistDawSessionUuid);
    xml.setAttribute ("name",             persistName);
    xml.setAttribute ("pair_pre_name",    persistPairName);
    xml.setAttribute ("pair_explicitly_disconnected", disconnected);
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
    namespace obs = hypha::observatory;
    const auto domain = observatoryDomainPreference();
    const auto level = obs::stateValue (obs::Domain::level);
    const auto measure = obs::stateValue (obs::Domain::measure);
    if (role == Role::Post && domain == obs::stateValue (obs::Domain::time))
        xml.setAttribute ("observatory_time_page", hypha::analysis_navigation::savedTimePage (timePagePreference()));
    const bool openMeasure = role == Role::Post && domain == measure;
    // 1.1.58/59 clamp the legacy field to 0..4: a raw 5 would open REFERENCE, not a fallback.
    xml.setAttribute ("observatory_domain", (int) (domain == measure ? level : domain));
    if (openMeasure) xml.setAttribute ("observatory_post_page", "measure");
    if (role == Role::Post) xml.setAttribute ("measure_view_mode", (int) measureModePreference());
    if (role == Role::Post) xml.setAttribute ("measure_auto_plan", (int) autoPlanPreference());
    // The last device-buffer choice preselects the next confirmation; it never confirms.
    if (role == Role::Post && rememberedDeviceBufferForState())
        xml.setAttribute ("device_buffer_last_choice", (int) rememberedDeviceBufferForState());
    xml.setAttribute ("observatory_target", (int) observatoryTargetPreference());
    xml.setAttribute ("observatory_time_range", (int) observatoryTimeRangePreference());
    if (const int split = preferredLevelSplit.load (std::memory_order_acquire); split >= 0)
        xml.setAttribute (hypha::level_split::preferenceKey, split);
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
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::stateRestored);
    // Revoke the old output before waiting for any non-RT pair operation.
    const auto restore = liveCompare.authority.restoringState();
    stateInformationSeen.store (true, std::memory_order_release); // after: whoever sees it also sees the restore under way
    // Even a preset restoring the same visible page creates a new observation boundary.
    { const juce::ScopedLock lock (handleLock);
      if (hyphaHandle != nullptr) kirin_hypha_watch_retire_format_observations (hyphaHandle); }
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (hypha::live_compare::afterLiveBlindRestoreFenceForTest) hypha::live_compare::afterLiveBlindRestoreFenceForTest();
   #endif
    const juce::ScopedLock pairLock (automaticPair.lock);
    legacyMeasureDefaulted.store (false, std::memory_order_release);
    legacyPairReplaced.store (false, std::memory_order_release);
    bool measurePreferenceInvalid = false;
    std::uint32_t restoredDeviceBuffer = 0;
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
    uint8_t restoredObservatoryDomain = 0, restoredMeasureMode = 0, restoredAutoPlan = 0;
    auto restoredTimePage = hypha::analysis_navigation::Page::meters;
    uint8_t restoredObservatoryTarget = 0;
    uint8_t restoredObservatoryTimeRange = 0, restoredLuChoice = 0, restoredMetricFace = 255;
    // 値の無い前の版の project は初めの形（利用者の最後の形は新しい挿し込みだけ）。
    int restoredLevelSplit = hypha::level_split::defaultPosition;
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

    // Reject unusable host state before either compatibility decoder. Empty
    // data is a normal callback; a nonempty unreadable chunk keeps its notice.
    constexpr int maxProjectStateBytes = 4 * 1024 * 1024;
    const bool readableSize = data != nullptr && sizeInBytes > 0 && sizeInBytes <= maxProjectStateBytes;
    if (auto xml = readableSize ? getXmlFromBinary (data, sizeInBytes) : nullptr)
    {
        if (xml->hasTagName ("KirinHyphaState"))
        {
            restoredLevelSplit = hypha::level_split::parsed (xml->getStringAttribute (hypha::level_split::preferenceKey));
           #if ! defined (KIRIN_HYPHA_U07Q)
            // Old states and malformed values leave the current host parameter unchanged.
            if (wrapperType == wrapperType_VST3)
            {
                const auto saved = xml->getStringAttribute ("vst3_bypass");
                if (saved == "0" || saved == "1")
                    if (auto* parameter = getBypassParameter())
                        parameter->setValue (saved == "1" ? 1.0f : 0.0f);
            }
           #endif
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
            // 1.1.59 already wrote this field as 0 or 1. A missing or malformed
            // field is not an instruction to undo a later user disconnect.
            const auto disconnectText = xml->getStringAttribute ("pair_explicitly_disconnected");
            if (const auto flag = hypha::state_restore::savedDisconnectFlag (disconnectText.toRawUTF8()))
                automaticPair.disconnected.store (*flag, std::memory_order_release);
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
                restoredDeviceBuffer = hypha::state_restore::savedBufferChoice (xml->getStringAttribute ("device_buffer_last_choice").toStdString());
                restoredAutoPlan = xml->getStringAttribute ("measure_auto_plan") == "1" ? 1 : 0;
                // Projects saved before this setting existed have no such field. They
                // open at the default without a notice; only a damaged value is reported.
                const auto mode = xml->getStringAttribute ("measure_view_mode");
                const bool usable = mode.length() == 1 && mode.containsOnly ("012");
                measurePreferenceInvalid = ! usable && xml->hasAttribute ("measure_view_mode");
                if (usable)
                    restoredMeasureMode = static_cast<uint8_t> (mode.getIntValue());
            }
            const auto savedInt = [&xml] (const char* key, int fallback) {
                return hypha::state_restore::savedInteger (xml->getStringAttribute (key).toStdString()).value_or (fallback);
            };
            const int displayStateVersion = savedInt ("display_state_version", 0);
            if (displayStateVersion >= 2)
            {
                namespace obs = hypha::observatory;
                const auto savedDomain = xml->getStringAttribute ("observatory_domain");
                const auto postPage = xml->getStringAttribute ("observatory_post_page");
                // Exact legacy LEVEL token only. A view choice, not authority to start a measurement.
                restoredObservatoryDomain = obs::stateValue(obs::savedDomainFromTokens(
                    role == Role::Post ? obs::Role::post : obs::Role::pre,
                    savedDomain.toRawUTF8(),postPage.toRawUTF8()));
                restoredObservatoryTarget = (uint8_t) juce::jlimit (
                    0, 1, savedInt ("observatory_target", 0));
                restoredObservatoryTimeRange = (uint8_t) juce::jlimit (
                    0, 4, savedInt ("observatory_time_range", 0));
                const auto savedSize = xml->getStringAttribute ("observatory_size");
                restoredObservatorySize = obs::savedSizePreset (savedSize.toRawUTF8());
                const auto preset = hypha::observatory::sizePresets[restoredObservatorySize];
                const auto restoredEditorSize = hypha::observatory::editorSizeFromState (
                    displayStateVersion,
                    restoredObservatorySize,
                    savedInt ("observatory_width", preset.width),
                    savedInt ("observatory_height", preset.height));
                restoredEditorWidth = restoredEditorSize.width;
                restoredEditorHeight = restoredEditorSize.height;
            }
            if (role == Role::Post
                && restoredObservatoryDomain == hypha::observatory::stateValue (hypha::observatory::Domain::time))
            {
                const auto savedPage = xml->getStringAttribute ("observatory_time_page");
                restoredTimePage = hypha::analysis_navigation::readSavedTimePage (savedPage.toRawUTF8());
            }
            if (displayStateVersion >= 4)
            {
                restoredMeterContext = hypha::meter_context::contextFromState (
                    savedInt ("meter_context", 1));
                restoredScaleMode = hypha::meter_context::scaleFromState (
                    savedInt ("scale_mode", 1));
            }
            if (displayStateVersion >= 5) restoredHybridVuOnRecord =
                xml->getBoolAttribute ("hybrid_vu_on_record", true);
            restoredAutoAlign = xml->getBoolAttribute ("live_auto_align", true);
            restoredWholeMatch = xml->getBoolAttribute ("live_match_all_played", false);
            restoredListenPre = xml->getBoolAttribute ("live_listen_pre", false);
            const auto savedLuChoice = xml->getStringAttribute ("vu_lu_choice");
            restoredLuChoice = savedLuChoice.length() == 1
                ? hypha::lu_needle::restoredChoiceDigit (savedLuChoice[0]) : 0;
            const auto savedVuFace = xml->getStringAttribute ("vu_face_metric");
            if (savedVuFace.length() == 1 && savedVuFace.containsOnly ("01234"))
                restoredMetricFace = static_cast<uint8_t> (hypha::metric_needle::normaliseFace (savedVuFace.getIntValue()));
            restored = true;
        }
    }

    // Existing Studio One projects contain the old nih-plug VST3 JSON state. The JUCE shell keeps
    // the same component CID and decodes that exact one-time legacy contract here, so switching the
    // shipped VST3 adapter does not fabricate new identities or lose the selected PRE name.
    if (! restored && readableSize)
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
    // A declared nonempty chunk with no buffer is also unreadable; only a
    // genuinely empty host callback has no missing-state notice.
    unreadableProjectState.store (! restored && sizeInBytes > 0,
                                  std::memory_order_release);


    if (restored)
    {
        if (role == Role::Post) rememberDeviceBuffer (restoredDeviceBuffer); // old state defaults to no remembered choice
        // The host may reuse a live POST for a chunk with the same pair and
        // 2MIX context. Neither of those changes will then end an audition.
        if (role == Role::Post)
        {
            localBlindProductSession.invalidate();
           #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
            appRefOutput.chooseApp (false);
            appRefOutput.returnForTrack();
           #endif
        }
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
        // Both decoders converge here, before publishing the restored locator or
        // enabling its writer. An old name is not authority to override the latch.
        const bool disconnected = automaticPair.disconnected.load (std::memory_order_acquire);
        if (disconnected)
        {
            restoredPairName.clear();
            restoredPairInstanceId.clear();
            restoredPairProjectHash.clear();
        }
        if ((restoredInstanceId.isNotEmpty() && restoredInstanceId != persistInstanceId)
            || restoredPairName.isNotEmpty() || restoredPairInstanceId.isNotEmpty()
            || restoredPairProjectHash.isNotEmpty() || disconnected)
            automaticPair.inhibited.store (true, std::memory_order_release);
        // Additive display state keeps established defaults for older JUCE and nih-plug states.
        persistShortTermLoudness.store (restoredShortTermLoudness, std::memory_order_release);
        preferredMeasureMode.store (restoredMeasureMode, std::memory_order_release);
        preferredAutoPlan.store (restoredAutoPlan, std::memory_order_release);
        legacyMeasureDefaulted.store (measurePreferenceInvalid, std::memory_order_release);
        preferredObservatoryDomain.store (restoredObservatoryDomain, std::memory_order_release);
        preferredObservatoryTarget.store (restoredObservatoryTarget, std::memory_order_release);
        preferredObservatoryTimeRange.store (restoredObservatoryTimeRange,
                                              std::memory_order_release);
        preferredSpectrumSize.store (restoredObservatorySize, std::memory_order_release);
        preferredLevelSplit.store (restoredLevelSplit, std::memory_order_release);
        levelSplitRestores.fetch_add (1u, std::memory_order_release); // 値を置いた後に数える。
        preferredEditorSize.store (hypha::observatory::packEditorSize (
            { restoredEditorWidth, restoredEditorHeight }), std::memory_order_release);
        // Restore shares DRUM admission, without writing a host change notification back.
        setMeterContextPreference (restoredMeterContext, false);
        preferredScaleMode.store (
            hypha::meter_context::stateValue (restoredScaleMode), std::memory_order_release);
        preferredHybridVuOnRecord.store (restoredHybridVuOnRecord, std::memory_order_release);
        preferredLuChoice.store (restoredLuChoice, std::memory_order_release);
        preferredMetricFace.store (restoredMetricFace, std::memory_order_release);
        // An old or malformed optional TIME page is History. This publishes
        // only the visual selection; previous observations and output stay retired.
        preferredTimePage.store (restoredTimePage, std::memory_order_release);
        if (restoredObservatoryDomain == hypha::observatory::stateValue (hypha::observatory::Domain::time))
            restoredTimeSerial.fetch_add (1, std::memory_order_release);
        // Once writes are enabled, the io_thread has already snapshotted path identity. Only the
        // live-editable name/pair fields may be applied at that point; the exact-path writer stays
        // coherent with its established identity.
        if (writesEnabled.load (std::memory_order_acquire))
        {
            // Hosts may apply copied state after prepare/enable. Keep this processor's already
            // claimed identity and never import another processor's saved exact-pair authority.
            const bool differentInstance = restoredInstanceId.isNotEmpty() && restoredInstanceId != persistInstanceId;
            const bool differentProject = restoredProjectUuid.isNotEmpty() && persistProjectUuid.isNotEmpty()
                && restoredProjectUuid != persistProjectUuid;
            if (differentInstance || differentProject)
            {
                const bool hadPair = restoredPairName.isNotEmpty() || restoredPairInstanceId.isNotEmpty()
                    || restoredPairProjectHash.isNotEmpty();
                legacyPairReplaced.store (role == Role::Post && hadPair
                    && ! automaticPair.disconnected.load (std::memory_order_acquire), std::memory_order_release);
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
