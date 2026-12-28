// Internal implementation fragment: included at the original scope.
void verifyObservatoryViewContract()
{
    ui_refinement::verify();
    lra_state_bounds::verify (activeFrame());
    verifyObservatoryBackdropContract();
    verifyObservatoryDomainBedContract();
    const auto meter = activeMeter();
    const auto delta = activeDelta();
    const auto watch = activeWatch();
    const auto history = historyFixture();
    observatory_world::Backdrop backdrop;
    KIRIN_OBSERVATORY_REQUIRE (backdrop.isValid());
    verifyObservatorySpecimenContract (backdrop);
    const auto wideCrop = observatory_world::aspectFillSourceBounds (1536, 1024, 1200, 630);
    KIRIN_OBSERVATORY_REQUIRE (std::abs (wideCrop.getWidth() - 1536.0f) < 0.01f);
    KIRIN_OBSERVATORY_REQUIRE (std::abs (wideCrop.getHeight() - 806.4f) < 0.1f);
    KIRIN_OBSERVATORY_REQUIRE (std::abs (wideCrop.getY() - 108.8f) < 0.1f);
    const auto tallCrop = observatory_world::aspectFillSourceBounds (1536, 1024, 600, 600);
    KIRIN_OBSERVATORY_REQUIRE (std::abs (tallCrop.getWidth() - 1024.0f) < 0.1f);
    KIRIN_OBSERVATORY_REQUIRE (std::abs (tallCrop.getX() - 256.0f) < 0.1f);
    juce::Image fillSource (juce::Image::RGB, 40, 20, true);
    fillSource.clear (fillSource.getBounds(), COL_FLORA);
    juce::Image fillTarget (juce::Image::RGB, 30, 30, true);
    fillTarget.clear (fillTarget.getBounds(), BG);
    {
        juce::Graphics graphics (fillTarget);
        observatory_world::drawAspectFill (graphics, fillSource, fillTarget.getBounds());
    }
    const auto platformFlora = fillSource.getPixelAt (
        fillSource.getWidth() / 2, fillSource.getHeight() / 2);
    KIRIN_OBSERVATORY_REQUIRE (sameRgbWithin (platformFlora, COL_FLORA, 2));
    for (int y = 0; y < fillTarget.getHeight(); ++y)
        for (int x = 0; x < fillTarget.getWidth(); ++x)
            KIRIN_OBSERVATORY_REQUIRE (
                sameRgbWithin (fillTarget.getPixelAt (x, y), platformFlora, 2));
    KIRIN_OBSERVATORY_REQUIRE (meter.field_size == KIRIN_STEREO_FIELD_SIZE);
    KIRIN_OBSERVATORY_REQUIRE (meter.field_observation_count == 30u);
    verifyRoleAtEverySize (observatory::Role::pre, meter, history);
    verifyRoleAtEverySize (observatory::Role::post, meter, history);
    verifyJungleAppearanceContract (meter, watch, history, activeFrame());

    const std::unique_ptr<observatory::View> preHeap (new observatory::View(observatory::Role::pre));
    auto& pre = *preHeap;
    pre.setWatchDisplay (watch, true);
    pre.setTarget (observatory::ObservationTarget::delta);
    KIRIN_OBSERVATORY_REQUIRE (pre.target() == observatory::ObservationTarget::absolute);
    pre.setDomain (observatory::Domain::frequency);
    KIRIN_OBSERVATORY_REQUIRE (pre.domain() == observatory::Domain::level);
    pre.setDomain (observatory::Domain::reference);
    KIRIN_OBSERVATORY_REQUIRE (pre.domain() == observatory::Domain::level);
    KIRIN_OBSERVATORY_REQUIRE (! pre.bodyOwnedByExternalAnalysis());

    const std::unique_ptr<observatory::View> postHeap (new observatory::View(observatory::Role::post));
    auto& post = *postHeap;
    post.setSize (600, 400);
    post.setMeterSnapshot (meter, true);
    post.setDeltaSnapshot (delta, true);
    post.setWatchDisplay (watch, true);
    post.setConnection ("PAIR DRUM", COL_LED_BLUE, observatory::ConnectionState::paired);
    post.setGuide ("MASKING 03:18", "3150-3700 HZ", true);
    post.setDomain (observatory::Domain::level);
    post.setObservatoryFrame (activeFrame(), true);
    verifySurroundObservatoryContract();
    verifyLevelStripScaleFits(); verifyLevelMeterNamesZeroAtItsHeight();
    verifyLevelValuesFit();
    verifyLevelFirstViewIsOneRow();
    verifyLiveCompareFooterContract();
    const std::unique_ptr<observatory::View> connectionProbeHeap (new observatory::View(observatory::Role::post));
    auto& connectionProbe = *connectionProbeHeap;
    connectionProbe.setSize (300, 200);
    connectionProbe.setObservatoryFrame (activeFrame(), true);
    connectionProbe.setConnection ("PAIR", COL_LED_BLUE,
                                   observatory::ConnectionState::waiting);
    const auto compactWaiting = render (connectionProbe);
    connectionProbe.setConnection ("PAIR", COL_LED_BLUE,
                                   observatory::ConnectionState::paired);
    KIRIN_OBSERVATORY_REQUIRE (connectionProbe.connection()
                               == observatory::ConnectionState::paired);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (compactWaiting, render (connectionProbe)) > 8);
    connectionProbe.setSize (600, 400);
    connectionProbe.setConnection ("PAIR", COL_LED_BLUE,
                                   observatory::ConnectionState::waiting);
    const auto observatoryWaiting = render (connectionProbe);
    connectionProbe.setConnection ("PAIR", COL_LED_BLUE,
                                   observatory::ConnectionState::paired);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (observatoryWaiting, render (connectionProbe)) > 8);
    const auto internalConnectionLabel = render (connectionProbe);
    connectionProbe.setExternalConnectionLabelVisible (true);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (internalConnectionLabel, render (connectionProbe)) > 8);
    connectionProbe.setExternalConnectionLabelVisible (false);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (internalConnectionLabel, render (connectionProbe)) == 0);
    post.setSize (300, 200);
    post.setTarget (observatory::ObservationTarget::absolute);
    post.setShortTermLoudness (false);
    post.setCompactMaximum (false);
    const auto compactCurrentMomentary = render (post);
    post.setCompactMaximum (true);
    const auto compactMaximumMomentary = render (post);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (compactCurrentMomentary, compactMaximumMomentary) > 100);
    post.setShortTermLoudness (true);
    KIRIN_OBSERVATORY_REQUIRE (
        differentPixels (compactMaximumMomentary, render (post)) == 0);
    post.setCompactMaximum (false);
    post.setTarget (observatory::ObservationTarget::delta);
    const auto compactDelta = render (post);
    auto alternateCrestFrame = activeFrame();
    alternateCrestFrame.delta.crest = 4.8;
    post.setObservatoryFrame (alternateCrestFrame, true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (compactDelta, render (post)) > 20);
    post.setShortTermLoudness (false);
    post.setTarget (observatory::ObservationTarget::absolute);
    post.setObservatoryFrame (activeFrame(), true);
    post.setSize (600, 400);
    const auto absolute = render (post);
    post.setObservatoryFrame ({}, false);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, render (post)) == 0);
    post.setWatchDisplay ({}, false);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, render (post)) > 20);
    post.setWatchDisplay (activeWatch(), true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, render (post)) == 0);
    auto noClipsMeter = meter;
    noClipsMeter.clip_events[0] = 0;
    noClipsMeter.clip_events[1] = 0;
    post.setMeterSnapshot (noClipsMeter, true);
    const auto noClips = render (post);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, noClips) > 20);
    post.setMeterSnapshot (meter, true);
    auto inactiveFrame = activeFrame();
    inactiveFrame.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
    inactiveFrame.meter.state = KIRIN_METER_SESSION_PAUSED;
    post.setObservatoryFrame (inactiveFrame, true);
    const auto inactive = render (post);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, inactive) > 500);
    auto bypassedFrame = inactiveFrame;
    bypassedFrame.signal_state = KIRIN_SIGNAL_STATE_BYPASSED;
    post.setObservatoryFrame (bypassedFrame, true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (inactive, render (post)) > 10);
    auto warmingFrame = activeFrame();
    warmingFrame.lra_state = KIRIN_LRA_WARMING;
    warmingFrame.lra_elapsed_seconds = 12.0;
    warmingFrame.meter.lra = 0.0;
    // Use the same presentation resolver as the ordinary LEVEL painter, not a copied rule.
    auto forty = warmingFrame;
    forty.lra_elapsed_seconds = 40.0;
    forty.meter.sample_rate = 48000;
    forty.meter.active_frames = forty.meter.observed_frames = 1920000;
    forty.meter.lra = 10.0;
    forty.signal_state = KIRIN_SIGNAL_STATE_ACTIVE;
    forty.meter.state = KIRIN_METER_SESSION_ACTIVE;
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, forty.meter) == KIRIN_LRA_WARMING);
    forty.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
    forty.meter.state = KIRIN_METER_SESSION_PAUSED;
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, forty.meter) == KIRIN_LRA_READY);
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::processedOnly (forty, forty.meter, false));
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::processedOnly (forty, forty.meter, true));
    forty.meter.lufs_i = -23.0;
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::integratedProcessedOnly (forty, forty.meter, true, false));
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::integratedProcessedOnly (forty, forty.meter, false, false));
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::integratedProcessedOnly (forty, forty.meter, true, true));
    auto invalidI = forty.meter;
    invalidI.lufs_i = std::nan ("");
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::integratedProcessedOnly (forty, invalidI, true, false));
    auto stale = forty.meter;
    ++stale.measurement_epoch;
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::integratedProcessedOnly (forty, stale, true, false));
    KIRIN_OBSERVATORY_REQUIRE (!observatory::stopped_lra::processedOnly (forty, stale, false));
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, stale) == KIRIN_LRA_WARMING);
    stale = forty.meter;
    stale.lra = std::nan ("");
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, stale) == KIRIN_LRA_WARMING);
    forty.signal_state = KIRIN_SIGNAL_STATE_BYPASSED;
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, forty.meter) == KIRIN_LRA_WARMING);
    forty.meter.state = KIRIN_METER_SESSION_EMPTY;
    forty.lra_state = KIRIN_LRA_UNAVAILABLE;
    KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (forty, forty.meter) == KIRIN_LRA_UNAVAILABLE);
    for (auto rate : {44100u, 48000u, 88200u, 96000u, 176400u, 192000u})
    {
        auto stopped = warmingFrame;
        stopped.signal_state = KIRIN_SIGNAL_STATE_INACTIVE;
        stopped.meter.state = KIRIN_METER_SESSION_PAUSED;
        stopped.meter.sample_rate = rate;
        stopped.meter.channels = 2;
        stopped.meter.active_frames = stopped.meter.observed_frames = 40ull * rate;
        stopped.meter.lufs_i = -23.0;
        stopped.meter.lra = 4.0;
        auto wrongRate = stopped.meter;
        wrongRate.sample_rate = rate == 48000u ? 44100u : 48000u;
        auto wrongChannels = stopped.meter;
        wrongChannels.channels = 1;
        KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (stopped, stopped.meter) == KIRIN_LRA_READY);
        KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::integratedProcessedOnly (stopped, stopped.meter, true, false));
        KIRIN_OBSERVATORY_REQUIRE (! observatory::stopped_lra::processedOnly (stopped, stopped.meter, true));
        for (const auto& staleFormat : {wrongRate, wrongChannels})
        {
            KIRIN_OBSERVATORY_REQUIRE (observatory::stopped_lra::shownState (stopped, staleFormat) == KIRIN_LRA_WARMING);
            KIRIN_OBSERVATORY_REQUIRE (! observatory::stopped_lra::integratedProcessedOnly (stopped, staleFormat, true, false));
            KIRIN_OBSERVATORY_REQUIRE (! observatory::stopped_lra::processedOnly (stopped, staleFormat, false));
        }
    }
    post.setObservatoryFrame (warmingFrame, true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, render (post)) > 20);
    post.setObservatoryFrame (activeFrame(), true);
    const auto outputPath = juce::SystemStats::getEnvironmentVariable (
        "KIRIN_OBSERVATORY_RENDER_OUTPUT", {});
    if (outputPath.isNotEmpty())
    {
        auto output = juce::File (outputPath).createOutputStream();
        KIRIN_OBSERVATORY_REQUIRE (output != nullptr && output->setPosition (0) && output->truncate().wasOk());
        KIRIN_OBSERVATORY_REQUIRE (
            juce::PNGImageFormat().writeImageToStream (absolute, *output));
    }
    post.setTarget (observatory::ObservationTarget::delta);
    const auto difference = render (post);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (absolute, difference) > 500);
    auto rejectedFrame = activeFrame();
    rejectedFrame.delta_available = 0u; rejectedFrame.delta.mode = KIRIN_DELTA_MODE_LAYOUT_MISMATCH;
    rejectedFrame.comparison_state = KIRIN_COMPARISON_STATE_REJECTED;
    rejectedFrame.comparison_reason = KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH;
    post.setObservatoryFrame (rejectedFrame, true);
    const auto rejected = render (post);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (difference, rejected) > 100);
    post.setObservatoryFrame (activeFrame(), true);
    auto observatoryCrestFrame = activeFrame();
    observatoryCrestFrame.delta.crest = 4.8;
    post.setObservatoryFrame (observatoryCrestFrame, true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (difference, render (post)) > 20);
    auto staleDeltaFrame = activeFrame();
    staleDeltaFrame.delta.mode = KIRIN_DELTA_MODE_STALE;
    staleDeltaFrame.delta_available = 1u;
    post.setObservatoryFrame (staleDeltaFrame, true);
    KIRIN_OBSERVATORY_REQUIRE (differentPixels (difference, render (post)) > 100);
    post.setObservatoryFrame (activeFrame(), true);
    KIRIN_OBSERVATORY_REQUIRE (post.domain() == observatory::Domain::level);
    post.setDomain (observatory::Domain::time);
    post.setHistory (history);
    KIRIN_OBSERVATORY_REQUIRE (post.domain() == observatory::Domain::time);
    KIRIN_OBSERVATORY_REQUIRE (post.target() == observatory::ObservationTarget::delta);
    post.setDomain (observatory::Domain::space);
    KIRIN_OBSERVATORY_REQUIRE (post.target() == observatory::ObservationTarget::absolute);
    post.setTarget (observatory::ObservationTarget::delta);
    KIRIN_OBSERVATORY_REQUIRE (post.target() == observatory::ObservationTarget::absolute);
    post.setDomain (observatory::Domain::reference);
    KIRIN_OBSERVATORY_REQUIRE (post.target() == observatory::ObservationTarget::absolute);
    KIRIN_OBSERVATORY_REQUIRE (post.bodyOwnedByExternalAnalysis());
    post.setDomain (observatory::Domain::level);
    KIRIN_OBSERVATORY_REQUIRE (post.target() == observatory::ObservationTarget::delta);
    post.setDomain (observatory::Domain::time);
    const auto request = post.historyRequest();
    KIRIN_OBSERVATORY_REQUIRE (request.resolution == KIRIN_METER_HISTORY_10_HZ);
    KIRIN_OBSERVATORY_REQUIRE (request.maxEntries == 300);
    KIRIN_OBSERVATORY_REQUIRE (request.maxOutputEntries <= 1'200);
    verifyObservatoryCaptureContract (post, pre, history, activeFrame(), inactiveFrame);
    verifyLevelPublication (activeFrame(), history);
}
